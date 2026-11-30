"""OKX public funding-rate and open-interest history for RESEARCH_ONLY expansion."""
from __future__ import annotations

import hashlib
import json
import math
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone
from pathlib import Path

from .data import _get
from .preregistration import UNIVERSE

HOUR_MS = 3_600_000
DAY_MS = 86_400_000
OI_PAGE_LIMIT = 100
FUNDING_PAGE_LIMIT = 400


def _parse_funding(rows: list[dict], inst_id: str) -> list[dict]:
    output = []
    for row in rows:
        try:
            ts = int(row["fundingTime"])
            rate = float(row["fundingRate"])
            realized_raw = row.get("realizedRate")
            realized = float(realized_raw) if realized_raw not in (None, "") else None
            if not math.isfinite(rate) or (realized is not None and not math.isfinite(realized)):
                continue
        except (KeyError, TypeError, ValueError):
            continue
        output.append({
            "timestamp_ms": ts,
            "instrument_id": inst_id,
            "funding_rate": rate,
            "realized_rate": realized,
            "next_funding_time_ms": int(row["nextFundingTime"]) if row.get("nextFundingTime") else None,
            "formula_type": row.get("formulaType"),
            "method": row.get("method"),
        })
    return output


def _parse_open_interest(rows: list[list[str]], inst_id: str) -> list[dict]:
    output = []
    for row in rows:
        if not isinstance(row, list) or len(row) < 3:
            continue
        try:
            ts = int(row[0])
            oi_contracts = float(row[1])
            oi_base = float(row[2])
            oi_usd = float(row[3]) if len(row) > 3 and row[3] not in (None, "") else None
            if not all(math.isfinite(x) and x >= 0 for x in (oi_contracts, oi_base)):
                continue
            if oi_usd is not None and (not math.isfinite(oi_usd) or oi_usd < 0):
                continue
        except (TypeError, ValueError):
            continue
        output.append({
            "timestamp_ms": ts,
            "instrument_id": inst_id,
            "oi_contracts": oi_contracts,
            "oi_base": oi_base,
            "oi_usd": oi_usd,
            "oi_usd_status": "PROVIDER_FIELD" if oi_usd is not None else "UNAVAILABLE_NOT_DERIVED",
        })
    return output


def fetch_funding_history(inst_id: str, start_ms: int, end_ms: int) -> list[dict]:
    if start_ms >= end_ms:
        raise ValueError("invalid_derivatives_time_range")
    by_ts: dict[int, dict] = {}
    cursor = end_ms
    pages = 0
    while cursor > start_ms:
        payload = _get("/api/v5/public/funding-rate-history", {
            "instId": inst_id, "after": str(cursor), "limit": str(FUNDING_PAGE_LIMIT)
        })
        page = _parse_funding(payload.get("data", []), inst_id)
        if not page:
            break
        for row in page:
            if start_ms <= row["timestamp_ms"] < end_ms:
                by_ts[row["timestamp_ms"]] = row
        oldest = min(row["timestamp_ms"] for row in page)
        if oldest >= cursor:
            raise RuntimeError(f"okx_funding_pagination_did_not_advance:{inst_id}:{cursor}")
        cursor = oldest
        pages += 1
        if pages > 20:
            raise RuntimeError(f"okx_funding_page_limit:{inst_id}")
        if oldest <= start_ms:
            break
    return [by_ts[key] for key in sorted(by_ts)]


def fetch_open_interest_history(inst_id: str, start_ms: int, end_ms: int) -> list[dict]:
    if start_ms >= end_ms:
        raise ValueError("invalid_derivatives_time_range")
    by_ts: dict[int, dict] = {}
    cursor = end_ms
    pages = 0
    while cursor > start_ms:
        payload = _get("/api/v5/rubik/stat/contracts/open-interest-history", {
            "instId": inst_id, "period": "1H", "end": str(cursor), "limit": str(OI_PAGE_LIMIT)
        })
        page = _parse_open_interest(payload.get("data", []), inst_id)
        if not page:
            break
        for row in page:
            if start_ms <= row["timestamp_ms"] < end_ms:
                by_ts[row["timestamp_ms"]] = row
        oldest = min(row["timestamp_ms"] for row in page)
        if oldest >= cursor:
            raise RuntimeError(f"okx_oi_pagination_did_not_advance:{inst_id}:{cursor}")
        cursor = oldest
        pages += 1
        if pages > 20:
            raise RuntimeError(f"okx_oi_page_limit:{inst_id}")
        if oldest <= start_ms:
            break
    return [by_ts[key] for key in sorted(by_ts)]


def fetch_derivatives_universe(start_ms: int, end_ms: int) -> dict:
    if end_ms - start_ms > 31 * DAY_MS:
        raise ValueError("derivatives_expansion_window_max_31_days")
    if start_ms >= end_ms or start_ms % HOUR_MS or end_ms % HOUR_MS:
        raise ValueError("invalid_hour_aligned_derivatives_window")

    def one(inst_id: str) -> tuple[str, dict]:
        return inst_id, {
            "funding": fetch_funding_history(inst_id, start_ms, end_ms),
            "open_interest_1h": fetch_open_interest_history(inst_id, start_ms, end_ms),
        }

    with ThreadPoolExecutor(max_workers=min(8, len(UNIVERSE))) as executor:
        results = dict(executor.map(one, UNIVERSE))
    return {
        "artifact_type": "cfss_research_derivatives_v1",
        "classification": "RESEARCH_ONLY",
        "provider": "OKX_PUBLIC_DERIVATIVES_DATA",
        "oi_period": "1H",
        "start_ms": start_ms,
        "end_ms": end_ms,
        "retrieved_at_utc": datetime.now(timezone.utc).isoformat(),
        "instruments": results,
    }


def derivatives_quality_report(dataset: dict, now_ms: int | None = None) -> dict:
    now_ms = now_ms or int(datetime.now(timezone.utc).timestamp() * 1000)
    expected = set(UNIVERSE)
    actual = set(dataset.get("instruments", {}))
    results = {}
    all_valid = actual == expected
    expected_oi_rows = max(0, (dataset["end_ms"] - dataset["start_ms"]) // HOUR_MS)
    for inst_id in UNIVERSE:
        instrument = dataset.get("instruments", {}).get(inst_id, {})
        funding = instrument.get("funding", [])
        oi = instrument.get("open_interest_1h", [])
        funding_ts = [int(row["timestamp_ms"]) for row in funding]
        oi_ts = [int(row["timestamp_ms"]) for row in oi]
        funding_unique = len(set(funding_ts)) == len(funding_ts)
        oi_unique = len(set(oi_ts)) == len(oi_ts)
        funding_ordered = funding_ts == sorted(funding_ts)
        oi_ordered = oi_ts == sorted(oi_ts)
        oi_gaps = sum(1 for left, right in zip(oi_ts, oi_ts[1:]) if right - left != HOUR_MS)
        oi_coverage = 100.0 * len(set(oi_ts)) / expected_oi_rows if expected_oi_rows else 0.0
        latest_oi = max(oi_ts) if oi_ts else None
        latest_oi_age_h = (now_ms - latest_oi) / HOUR_MS if latest_oi else None
        latest_funding = max(funding_ts) if funding_ts else None
        latest_funding_age_h = (now_ms - latest_funding) / HOUR_MS if latest_funding else None
        oi_grid_aligned = bool(oi_ts) and all(ts % HOUR_MS == 0 for ts in oi_ts)
        oi_in_window = all(dataset["start_ms"] <= ts < dataset["end_ms"] for ts in oi_ts)
        funding_in_window = all(dataset["start_ms"] <= ts < dataset["end_ms"] for ts in funding_ts)
        invalid_funding = sum(
            1 for row in funding
            if not math.isfinite(float(row["funding_rate"])) or
            (row.get("realized_rate") is not None and not math.isfinite(float(row["realized_rate"])))
        )
        invalid_oi = sum(
            1 for row in oi
            if not math.isfinite(float(row["oi_contracts"])) or
            not math.isfinite(float(row["oi_base"])) or
            float(row["oi_contracts"]) < 0 or float(row["oi_base"]) < 0
        )
        funding_intervals = sorted({
            right - left for left, right in zip(funding_ts, funding_ts[1:])
        })
        ok = (
            len(funding) >= 30 and bool(oi) and funding_unique and oi_unique and
            funding_ordered and oi_ordered and funding_in_window and oi_in_window and
            oi_grid_aligned and invalid_funding == 0 and invalid_oi == 0 and
            oi_coverage >= 95.0 and latest_oi_age_h is not None and latest_oi_age_h <= 3.0 and
            latest_funding_age_h is not None and latest_funding_age_h <= 24.0
        )
        all_valid = all_valid and ok
        results[inst_id] = {
            "funding_rows": len(funding),
            "funding_unique_timestamps": funding_unique,
            "funding_ordered": funding_ordered,
            "funding_observed_intervals_ms": funding_intervals,
            "funding_coverage_status": "NOT_RATE_EXPECTED_INTERVALS_REPORTED",
            "funding_in_window": funding_in_window,
            "latest_funding_age_hours": round(latest_funding_age_h, 3) if latest_funding_age_h is not None else None,
            "invalid_funding_rows": invalid_funding,
            "oi_rows": len(oi),
            "oi_unique_timestamps": oi_unique,
            "oi_ordered": oi_ordered,
            "oi_hourly_gaps": oi_gaps,
            "oi_hourly_grid_aligned": oi_grid_aligned,
            "oi_in_window": oi_in_window,
            "oi_expected_rows": expected_oi_rows,
            "oi_coverage_pct": round(oi_coverage, 4),
            "oi_invalid_rows": invalid_oi,
            "latest_oi_age_hours": round(latest_oi_age_h, 3) if latest_oi_age_h is not None else None,
            "status": "PASS" if ok else "DEGRADED",
        }
    payload = {
        "provider": dataset["provider"],
        "oi_period": dataset["oi_period"],
        "start_ms": dataset["start_ms"],
        "end_ms": dataset["end_ms"],
        "instruments": dataset["instruments"],
    }
    return {
        "classification": "RESEARCH_ONLY",
        "status": "PASS" if all_valid and len(results) == 9 else "DEGRADED",
        "provider": dataset["provider"],
        "expected_instruments": list(UNIVERSE),
        "missing_instruments": sorted(expected - actual),
        "unexpected_instruments": sorted(actual - expected),
        "instruments": results,
        "raw_payload_sha256": hashlib.sha256(
            json.dumps(dataset, sort_keys=True, separators=(",", ":")).encode()
        ).hexdigest(),
        "market_data_sha256": hashlib.sha256(
            json.dumps(payload, sort_keys=True, separators=(",", ":")).encode()
        ).hexdigest(),
        "limitations": [
            "Funding history endpoint exposes only a limited recent history window; this experiment requests up to 31 days.",
            "OI is one-hour aggregate data; raw provider fields are retained and no USD value is fabricated.",
            "Single venue (OKX); this is not an independent cross-venue confirmation.",
            "Funding settlement interval can vary; expected funding coverage is not inferred from a fixed 8-hour schedule.",
            "All records are RESEARCH_ONLY and do not promote a strategy or Stage 2.",
        ],
    }


def save_derivatives_dataset(dataset: dict, path: str | Path) -> None:
    target = Path(path)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(dataset, allow_nan=False, separators=(",", ":")) + "\n", encoding="utf-8")


def load_derivatives_dataset(path: str | Path) -> dict:
    dataset = json.loads(Path(path).read_text(encoding="utf-8"))
    if dataset.get("classification") != "RESEARCH_ONLY" or dataset.get("artifact_type") != "cfss_research_derivatives_v1":
        raise ValueError("not_a_research_derivatives_dataset")
    return dataset
