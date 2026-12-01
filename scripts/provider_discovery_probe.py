#!/usr/bin/env python3
"""Read-only public futures provider discovery probe; no credentials or trading APIs."""
from __future__ import annotations

import json
import time
import urllib.error
import urllib.parse
import urllib.request
from datetime import datetime, timezone

NOW_MS = int(time.time() * 1000)
START_MS = NOW_MS - 30 * 24 * 60 * 60 * 1000
HEADERS = {"Accept": "application/json", "User-Agent": "CFSS-V21-public-provider-discovery/2.0"}
SENSITIVE_KEYS = {"api_key", "apikey", "secret", "token", "signature", "sign"}
FRESHNESS_LIMIT_HOURS = {
    "candles": 2.5,
    "funding": 12.0,
    "open_interest": 2.5,
    "contract_stats": 2.5,
}
REQUIRED_30D_COVERAGE_ENDPOINTS = {
    "funding_30d", "contract_stats_30d", "history_candles_30d",
    "funding_history", "open_interest_history_1h", "funding_history_30d",
}
MIN_30D_COVERAGE_DAYS = 29.0


def request_json(name: str, url: str, method: str = "GET", body: dict | None = None) -> dict:
    payload = None if body is None else json.dumps(body, separators=(",", ":")).encode()
    headers = dict(HEADERS)
    if payload is not None:
        headers["Content-Type"] = "application/json"
    request = urllib.request.Request(url, data=payload, headers=headers, method=method)
    started = time.monotonic()
    try:
        with urllib.request.urlopen(request, timeout=18) as response:
            raw = response.read(4_000_000)
            status = response.status
            response_headers = dict(response.headers.items())
        parsed = json.loads(raw.decode("utf-8"))
        return {
            "endpoint": name, "http_status": status, "transport": "OK",
            "latency_ms": round((time.monotonic() - started) * 1000, 2),
            "payload": parsed, "response_bytes": len(raw),
            "rate_limit_headers": {
                k: v for k, v in response_headers.items()
                if "rate" in k.lower() or "limit" in k.lower()
            },
        }
    except urllib.error.HTTPError as exc:
        return {
            "endpoint": name, "http_status": exc.code, "transport": "HTTP_ERROR",
            "latency_ms": round((time.monotonic() - started) * 1000, 2),
            "payload": None, "error_class": "http_error",
        }
    except Exception as exc:
        return {
            "endpoint": name, "http_status": None, "transport": "ERROR",
            "latency_ms": round((time.monotonic() - started) * 1000, 2),
            "payload": None, "error_class": type(exc).__name__,
        }


def _dict_rows(value) -> list[dict]:
    if not isinstance(value, list):
        return []
    return [row for row in value if isinstance(row, dict)]


def rows_from(provider: str, endpoint: str, payload) -> list[dict]:
    """Normalize provider payloads into named records without inventing values."""
    if provider == "hyperliquid" and endpoint == "meta_and_asset_contexts":
        if not isinstance(payload, list) or len(payload) != 2:
            return []
        meta, contexts = payload
        if not isinstance(meta, dict) or not isinstance(meta.get("universe"), list):
            return []
        if not isinstance(contexts, list):
            return []
        normalized = []
        for instrument, context in zip(meta["universe"], contexts):
            if isinstance(instrument, dict) and isinstance(context, dict):
                normalized.append({**instrument, **context})
        return normalized

    value = payload
    if isinstance(payload, dict):
        for key in ("data", "result", "list", "resultList", "rows"):
            candidate = payload.get(key)
            if isinstance(candidate, (list, dict)):
                value = candidate
                break
        if isinstance(value, dict):
            for child in ("list", "resultList", "rows", "data"):
                candidate = value.get(child)
                if isinstance(candidate, list):
                    value = candidate
                    break

    if not isinstance(value, list):
        return []
    if provider == "bitget" and endpoint in ("candles_1h", "history_candles_30d"):
        # Bitget candle arrays: timestamp, open, high, low, close, base volume, quote volume.
        keys = ("timestamp", "open", "high", "low", "close", "base_volume", "quote_volume")
        result = []
        for row in value:
            if isinstance(row, (list, tuple)):
                result.append({key: row[i] for i, key in enumerate(keys) if i < len(row)})
            elif isinstance(row, dict):
                result.append(row)
        return result
    return _dict_rows(value)


def envelope_success(provider: str, payload) -> bool:
    if provider in ("gate", "hyperliquid"):
        return isinstance(payload, (list, dict))
    if not isinstance(payload, dict):
        return False
    if provider == "bitget":
        return str(payload.get("code")) == "00000"
    if provider == "bingx":
        return str(payload.get("code")) in ("0", "200")
    return False


def _timestamp_ms(row: dict) -> int | None:
    for key in ("time", "t", "T", "timestamp", "timestamp_ms", "fundingTime",
                "fundingRateTimestamp", "openTime", "ts"):
        value = row.get(key)
        try:
            number = int(float(value))
        except (TypeError, ValueError, OverflowError):
            continue
        if number > 10_000_000_000_000:
            number //= 1000
        elif number < 10_000_000_000:
            number *= 1000
        if number > 0:
            return number
    return None


def summarize(provider: str, result: dict, expected_fields: list[str]) -> dict:
    payload = result.pop("payload", None)
    endpoint = result.get("endpoint", "").split(".", 1)[-1]
    rows = rows_from(provider, endpoint, payload)
    first = rows[0] if rows else {}
    present = sorted(k for k in expected_fields if k in first)
    missing = sorted(set(expected_fields) - set(present))
    timestamps = [ts for row in rows if (ts := _timestamp_ms(row)) is not None]
    span_days = (max(timestamps) - min(timestamps)) / 86_400_000 if len(timestamps) > 1 else 0.0
    newest_age_hours = (NOW_MS - max(timestamps)) / 3_600_000 if timestamps else None

    transport_success = result.get("transport") == "OK" and result.get("http_status") == 200
    envelope_ok = envelope_success(provider, payload)
    schema_valid = bool(rows) and not missing
    time_series = any(word in endpoint for word in ("candles", "funding", "open_interest", "contract_stats"))
    if not transport_success:
        freshness = "NOT_EVALUATED"
    elif not time_series:
        freshness = "NOT_APPLICABLE"
    elif newest_age_hours is None:
        freshness = "UNKNOWN"
    else:
        threshold = next((limit for key, limit in FRESHNESS_LIMIT_HOURS.items() if key in endpoint), 2.5)
        freshness = "FRESH" if -0.1 <= newest_age_hours <= threshold else "STALE"

    api_success = transport_success and envelope_ok and schema_valid
    requires_30d = endpoint in REQUIRED_30D_COVERAGE_ENDPOINTS
    if not rows:
        coverage = "NO_DATA" if requires_30d else "NOT_REQUIRED"
    elif not requires_30d:
        coverage = "NOT_REQUIRED"
    elif len(timestamps) < 2:
        coverage = "UNKNOWN"
    elif span_days >= MIN_30D_COVERAGE_DAYS:
        coverage = "SUFFICIENT"
    else:
        coverage = "PARTIAL"

    endpoint_usable = api_success and freshness not in ("STALE", "UNKNOWN", "NOT_EVALUATED")
    if requires_30d and coverage != "SUFFICIENT":
        endpoint_usable = False
    if api_success and freshness == "NOT_APPLICABLE":
        endpoint_usable = not requires_30d or coverage == "SUFFICIENT"

    return {
        **result,
        "transport_success": transport_success,
        "envelope_success": envelope_ok,
        "schema_valid": schema_valid,
        "api_success": api_success,
        "endpoint_usable": endpoint_usable,
        "row_count": len(rows),
        "expected_fields_present_in_first_row": present,
        "expected_fields_missing_in_first_row": missing,
        "timestamped_rows": len(timestamps),
        "observed_span_days": round(span_days, 3),
        "newest_record_age_hours": round(newest_age_hours, 3) if newest_age_hours is not None else None,
        "freshness_status": freshness,
        "coverage_status": coverage,
        "coverage_required_days": MIN_30D_COVERAGE_DAYS if requires_30d else None,
        "sample_row_keys": sorted(k for k in first.keys() if k.lower() not in SENSITIVE_KEYS)[:40],
        "payload_shape": "array" if isinstance(payload, list) else type(payload).__name__,
    }


def main() -> int:
    q = urllib.parse.urlencode
    endpoints = []

    gate = "https://api.gateio.ws/api/v4/futures/usdt"
    endpoints += [
        ("gate", "contracts", f"{gate}/contracts?{q({'contract':'BTC_USDT'})}", "GET", None,
         ["name", "quanto_multiplier", "order_size_min", "in_delisting"]),
        ("gate", "tickers", f"{gate}/tickers?{q({'contract':'BTC_USDT'})}", "GET", None,
         ["contract", "last", "mark_price", "index_price", "funding_rate", "volume_24h"]),
        ("gate", "candles_1h", f"{gate}/candlesticks?{q({'contract':'BTC_USDT','interval':'1h','limit':20})}", "GET", None,
         ["t", "o", "h", "l", "c", "v"]),
        ("gate", "funding_30d", f"{gate}/funding_rate?{q({'contract':'BTC_USDT','from':int(START_MS/1000),'to':int(NOW_MS/1000),'limit':1000})}", "GET", None,
         ["t", "r"]),
        ("gate", "contract_stats_30d", f"{gate}/contract_stats?{q({'contract':'BTC_USDT','from':int(START_MS/1000),'interval':'1h','limit':1000})}", "GET", None,
         ["time", "open_interest", "open_interest_usd", "long_liq_size", "short_liq_size"]),
    ]

    bitget = "https://api.bitget.com/api/v3/market"
    endpoints += [
        ("bitget", "instruments", f"{bitget}/instruments?{q({'category':'USDT-FUTURES','symbol':'BTCUSDT'})}", "GET", None,
         ["symbol", "category", "baseCoin", "status", "launchTime", "instrumentType"]),
        ("bitget", "candles_1h", f"{bitget}/candles?{q({'category':'USDT-FUTURES','symbol':'BTCUSDT','interval':'1H','limit':20})}", "GET", None,
         ["timestamp", "open", "high", "low", "close", "base_volume"]),
        ("bitget", "history_candles_30d", f"{bitget}/history-candles?{q({'category':'USDT-FUTURES','symbol':'BTCUSDT','interval':'1H','startTime':START_MS,'endTime':NOW_MS,'limit':100})}", "GET", None,
         ["timestamp", "open", "high", "low", "close", "base_volume"]),
        ("bitget", "funding_history", f"{bitget}/history-fund-rate?{q({'category':'USDT-FUTURES','symbol':'BTCUSDT','limit':100})}", "GET", None,
         ["symbol", "fundingRate", "fundingRateTimestamp"]),
        ("bitget", "open_interest_history_1h", f"{bitget}/open-interest-history?{q({'symbol':'BTCUSDT','period':'1h'})}", "GET", None,
         ["symbol", "openInterest", "openInterestValue", "timestamp"]),
    ]

    bingx = "https://open-api.bingx.com/openApi/swap"
    endpoints += [
        ("bingx", "contracts", f"{bingx}/v2/quote/contracts?{q({'symbol':'BTC-USDT'})}", "GET", None,
         ["symbol", "status", "size"]),
        ("bingx", "candles_1h", f"{bingx}/v3/quote/klines?{q({'symbol':'BTC-USDT','interval':'1h','limit':20})}", "GET", None,
         ["open", "high", "low", "close", "volume", "time"]),
        ("bingx", "funding_history", f"{bingx}/v2/quote/fundingRate?{q({'symbol':'BTC-USDT','limit':100})}", "GET", None,
         ["symbol", "fundingRate", "fundingTime"]),
        ("bingx", "open_interest_current", f"{bingx}/v2/quote/openInterest?{q({'symbol':'BTC-USDT'})}", "GET", None,
         ["symbol", "openInterest"]),
    ]

    hyper = "https://api.hyperliquid.xyz/info"
    endpoints += [
        ("hyperliquid", "meta_and_asset_contexts", hyper, "POST",
         {"type":"metaAndAssetCtxs"}, ["funding", "openInterest", "markPx", "oraclePx"]),
        ("hyperliquid", "candles_1h", hyper, "POST",
         {"type":"candleSnapshot","req":{"coin":"BTC","interval":"1h","startTime":START_MS,"endTime":NOW_MS}},
         ["t","T","o","h","l","c","v"]),
        ("hyperliquid", "funding_history_30d", hyper, "POST",
         {"type":"fundingHistory","coin":"BTC","startTime":START_MS,"endTime":NOW_MS},
         ["time","fundingRate","premium"]),
    ]

    results = []
    for provider, name, url, method, body, fields in endpoints:
        raw = request_json(f"{provider}.{name}", url, method, body)
        results.append(summarize(provider, raw, fields))
        time.sleep(0.12)

    output = {
        "schema_version": "2.0.0",
        "artifact_type": "cfss_public_futures_provider_discovery_v2",
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "probe_asset": "BTC-USDT perpetual where supported",
        "requested_history_days": 30,
        "credentials_used": False,
        "private_endpoints_used": False,
        "order_endpoints_used": False,
        "providers": results,
        "qualification_note": "Transport, provider envelope, schema and freshness are reported separately. Endpoint usability is not legal, geographic, long-term reliability, field-semantics, or cross-venue qualification.",
    }
    print(json.dumps(output, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
