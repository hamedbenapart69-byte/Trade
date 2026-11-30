"""One-off RESEARCH_ONLY evaluation of CoinMarketCap Keyless Public API.

This module deliberately does not provide a production provider adapter.
It stores no raw response and no quoted market values. It records identity,
field presence, freshness, and a hash for a bounded technical evaluation.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import time
import urllib.error
import urllib.parse
import urllib.request
from datetime import datetime, timezone
from pathlib import Path

BASE_URL = "https://pro-api.coinmarketcap.com/public-api"
ENDPOINT = "/v3/cryptocurrency/listings/latest"
USER_AGENT = "CFSS-Research-Lab/1.0 (one-off keyless provider evaluation; read-only)"
MAX_AGE_MS = 15 * 60 * 1000
ASSET_IDS = {
    "BTC": "1",
    "ETH": "1027",
    "SOL": "5426",
    "BNB": "1839",
    "XRP": "52",
    "DOGE": "74",
    "ADA": "2010",
    "LINK": "1975",
    "AVAX": "5805",
}
ID_TO_SYMBOL = {value: key for key, value in ASSET_IDS.items()}


def _utc_ms(value: str) -> int | None:
    if not isinstance(value, str) or not value.strip():
        return None
    try:
        parsed = datetime.fromisoformat(value.replace("Z", "+00:00"))
        if parsed.tzinfo is None:
            return None
        return int(parsed.timestamp() * 1000)
    except (TypeError, ValueError, OverflowError):
        return None


def _positive_number(value: object) -> bool:
    try:
        number = float(value)
    except (TypeError, ValueError, OverflowError):
        return False
    return number > 0 and number < float("inf")


def _rows(data: object) -> list[dict]:
    if isinstance(data, list):
        return [row for row in data if isinstance(row, dict)]
    if isinstance(data, dict):
        return [row for row in data.values() if isinstance(row, dict)]
    return []


def evaluate_payload(payload: dict, *, retrieved_at_ms: int) -> dict:
    """Validate exactly nine registered identities without retaining quote values."""
    data = payload.get("data") if isinstance(payload, dict) else None
    rows = _rows(data)
    seen: dict[str, int] = {}
    assets: dict[str, dict] = {}
    identity_errors: list[str] = []

    for row in rows:
        asset_id = str(row.get("id", ""))
        expected_symbol = ID_TO_SYMBOL.get(asset_id)
        if expected_symbol is None:
            continue
        symbol = str(row.get("symbol", "")).upper()
        if symbol != expected_symbol:
            identity_errors.append(f"id_symbol_mismatch:{asset_id}:{symbol}")
            continue
        seen[expected_symbol] = seen.get(expected_symbol, 0) + 1
        quote = row.get("quote", row.get("quotes"))
        usd = quote.get("USD") if isinstance(quote, dict) else None
        if not isinstance(usd, dict) and isinstance(quote, list):
            usd = next((q for q in quote if isinstance(q, dict) and q.get("symbol") == "USD"), None)
        if not isinstance(usd, dict):
            usd = {}
        fields = {
            "price": _positive_number(usd.get("price")),
            "market_cap": _positive_number(usd.get("market_cap")),
            "volume_24h": _positive_number(usd.get("volume_24h")),
        }
        source_time = _utc_ms(usd.get("last_updated") or row.get("last_updated"))
        age_ms = retrieved_at_ms - source_time if source_time is not None else None
        fresh = age_ms is not None and 0 <= age_ms <= MAX_AGE_MS
        valid = all(fields.values()) and fresh
        assets[expected_symbol] = {
            "canonical_symbol": expected_symbol,
            "provider_asset_id": asset_id,
            "market_cap_rank": row.get("cmc_rank") if isinstance(row.get("cmc_rank"), int) else None,
            "identity_status": "PASS",
            "required_fields_present": fields,
            "field_coverage_status": "PASS" if all(fields.values()) else "DEGRADED",
            "last_updated_utc": datetime.fromtimestamp(source_time / 1000, timezone.utc).isoformat().replace("+00:00", "Z") if source_time is not None else None,
            "age_ms": age_ms,
            "freshness_status": "FRESH" if fresh else "STALE_OR_UNAVAILABLE",
            "status": "PASS" if valid else "DEGRADED",
        }

    duplicates = sorted(symbol for symbol, count in seen.items() if count != 1)
    missing = sorted(set(ASSET_IDS) - set(assets))
    market_wide_sample_count = len(rows)
    valid_assets = market_wide_sample_count >= 100 and len(assets) == 9 and not missing and not duplicates and not identity_errors and all(
        row["status"] == "PASS" for row in assets.values()
    )
    raw_bytes = json.dumps(payload, sort_keys=True, separators=(",", ":"), allow_nan=False).encode("utf-8")
    return {
        "schema_version": "1.0.0",
        "artifact_type": "cfss_cmc_keyless_evaluation_v1",
        "classification": "RESEARCH_ONLY",
        "provider": "coinmarketcap",
        "access_mode": "KEYLESS_PUBLIC_API_NO_ACCOUNT_NO_API_KEY",
        "endpoint": BASE_URL + ENDPOINT,
        "purpose": "ONE_OFF_PROVIDER_TECHNICAL_EVALUATION",
        "status": "PASS_RESEARCH_ONLY" if valid_assets else "DEGRADED",
        "required_asset_count": 9,
        "matched_asset_count": len(assets),
        "market_wide_sample_count": market_wide_sample_count,
        "market_wide_sample_status": "PASS_TOP_100" if market_wide_sample_count >= 100 else "DEGRADED_INCOMPLETE_SAMPLE",
        "missing_assets": missing,
        "duplicate_assets": duplicates,
        "identity_errors": identity_errors,
        "assets": [assets[symbol] for symbol in sorted(assets)],
        "retrieved_at_utc": datetime.fromtimestamp(retrieved_at_ms / 1000, timezone.utc).isoformat().replace("+00:00", "Z"),
        "raw_payload_sha256": hashlib.sha256(raw_bytes).hexdigest(),
        "raw_payload_stored": False,
        "market_values_stored": False,
        "license_status": "KEYLESS_EVALUATION_ONLY",
        "production_eligible": False,
        "regional_eligibility_status": "NOT_CERTIFIED",
        "stage2_credit": False,
        "limitations": [
            "CoinMarketCap documents the keyless Listings Latest endpoint for prototypes, evaluation and one-off queries; this run is not a production entitlement.",
            "No personal account, API key, user attestation or legal eligibility declaration is used.",
            "No raw payload or quoted price, market-cap or volume values are persisted.",
            "A successful technical response does not establish production license, regional eligibility, source independence or Stage 2 acceptance.",
        ],
    }


def fetch_live(timeout_seconds: int = 15) -> tuple[dict, int, int]:
    params = {"start": "1", "limit": "100", "convert": "USD"}
    url = BASE_URL + ENDPOINT + "?" + urllib.parse.urlencode(params)
    request = urllib.request.Request(url, headers={"Accept": "application/json", "User-Agent": USER_AGENT})
    attempts = 0
    while attempts < 2:
        attempts += 1
        try:
            with urllib.request.urlopen(request, timeout=timeout_seconds) as response:
                http_status = int(response.status)
                body = response.read()
            payload = json.loads(body.decode("utf-8"))
            return payload, http_status, attempts
        except urllib.error.HTTPError as error:
            error_body = error.read(2048).decode("utf-8", errors="replace")
            if error.code in (429, 500, 502, 503, 504) and attempts < 2:
                time.sleep(2)
                continue
            provider_error = ""
            try:
                error_json = json.loads(error_body)
                status = error_json.get("status", {})
                if isinstance(status, dict):
                    provider_error = (
                        f":cmc_code={status.get('error_code')}"
                        f":cmc_message={str(status.get('error_message', ''))[:180]}"
                    )
            except json.JSONDecodeError:
                provider_error = f":body={error_body[:180]}"
            return {"_transport_error": f"http_{error.code}{provider_error}"}, int(error.code), attempts
        except (urllib.error.URLError, TimeoutError, json.JSONDecodeError, UnicodeDecodeError) as error:
            return {"_transport_error": f"{type(error).__name__}:{str(error)[:200]}"}, 0, attempts
    return {"_transport_error": "retry_exhausted"}, 0, attempts


def main() -> int:
    parser = argparse.ArgumentParser(description="One-off RESEARCH_ONLY CoinMarketCap keyless API evaluation")
    parser.add_argument("--output", default="artifacts/cmc-keyless-evaluation.json")
    args = parser.parse_args()
    payload, http_status, attempts = fetch_live()
    retrieved_at_ms = int(datetime.now(timezone.utc).timestamp() * 1000)
    result = evaluate_payload(payload, retrieved_at_ms=retrieved_at_ms) if "_transport_error" not in payload else {
        "schema_version": "1.0.0",
        "artifact_type": "cfss_cmc_keyless_evaluation_v1",
        "classification": "RESEARCH_ONLY",
        "provider": "coinmarketcap",
        "access_mode": "KEYLESS_PUBLIC_API_NO_ACCOUNT_NO_API_KEY",
        "status": "UNAVAILABLE",
        "http_status": http_status,
        "request_attempts": attempts,
        "error": payload["_transport_error"],
        "matched_asset_count": 0,
        "required_asset_count": 9,
        "production_eligible": False,
        "stage2_credit": False,
    }
    result["http_status"] = http_status
    result["request_attempts"] = attempts
    target = Path(args.output)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(result, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    print(json.dumps({
        "classification": result.get("classification"),
        "status": result.get("status"),
        "matched_asset_count": result.get("matched_asset_count"),
        "market_wide_sample_count": result.get("market_wide_sample_count"),
        "required_asset_count": result.get("required_asset_count"),
        "production_eligible": False,
        "stage2_credit": False,
        "output": str(target),
    }, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())