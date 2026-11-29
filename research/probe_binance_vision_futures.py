#!/usr/bin/env python3
"""Read-only two-year AVAXUSDT 1h Binance Vision archive verification.

This probe validates OHLCV archives only. Binance Vision metrics/OI are
intentionally excluded until timestamp semantics are independently verified.
"""
from __future__ import annotations

import concurrent.futures
import hashlib
import io
import json
import re
import zipfile
import time
from datetime import date, datetime, timedelta, timezone
from pathlib import Path

import requests

BASE = "https://data.binance.vision/data/futures/um"
SYMBOL = "AVAXUSDT"
INTERVAL = "1h"
START_UTC = datetime(2024, 11, 29, tzinfo=timezone.utc)
END_EXCLUSIVE_UTC = datetime(2026, 11, 29, tzinfo=timezone.utc)
EXPECTED_BARS = 17_520
TIMEOUT = (10, 45)
MAX_WORKERS = 8


def month_iter(start: date, end_exclusive: date):
    year, month = start.year, start.month
    while (year, month) < (end_exclusive.year, end_exclusive.month):
        yield f"{year:04d}-{month:02d}"
        if month == 12:
            year, month = year + 1, 1
        else:
            month += 1


def archive_jobs():
    jobs = []
    for month in month_iter(START_UTC.date().replace(day=1), END_EXCLUSIVE_UTC.date().replace(day=1)):
        jobs.append(("monthly", month))
    day = END_EXCLUSIVE_UTC.date().replace(day=1)
    while day < END_EXCLUSIVE_UTC.date():
        jobs.append(("daily", day.isoformat()))
        day += timedelta(days=1)
    return jobs


def archive_url(period: str, stamp: str) -> str:
    if period == "monthly":
        return (
            f"{BASE}/monthly/klines/{SYMBOL}/{INTERVAL}/"
            f"{SYMBOL}-{INTERVAL}-{stamp}.zip"
        )
    return (
        f"{BASE}/daily/klines/{SYMBOL}/{INTERVAL}/"
        f"{SYMBOL}-{INTERVAL}-{stamp}.zip"
    )


def verify_archive(job: tuple[str, str]) -> dict:
    period, stamp = job
    url = archive_url(period, stamp)
    try:
        response = requests.get(url, timeout=TIMEOUT)
        if response.status_code != 200:
            return {
                "period": period, "stamp": stamp, "url": url,
                "status": "ARCHIVE_UNAVAILABLE", "http_status": response.status_code,
                "timestamps_ms": [],
            }

        checksum_response = requests.get(url + ".CHECKSUM", timeout=TIMEOUT)
        if checksum_response.status_code != 200:
            return {
                "period": period, "stamp": stamp, "url": url,
                "status": "CHECKSUM_UNAVAILABLE", "archive_bytes": len(response.content),
                "timestamps_ms": [],
            }
        match = re.search(r"\b([a-fA-F0-9]{64})\b", checksum_response.text)
        if not match:
            return {
                "period": period, "stamp": stamp, "url": url,
                "status": "CHECKSUM_FORMAT_INVALID", "timestamps_ms": [],
            }
        expected = match.group(1).lower()
        actual = hashlib.sha256(response.content).hexdigest()
        if actual != expected:
            return {
                "period": period, "stamp": stamp, "url": url,
                "status": "CHECKSUM_MISMATCH", "expected_sha256": expected,
                "actual_sha256": actual, "timestamps_ms": [],
            }

        timestamps = []
        with zipfile.ZipFile(io.BytesIO(response.content)) as archive:
            csv_members = [name for name in archive.namelist() if name.lower().endswith(".csv")]
            if not csv_members:
                return {
                    "period": period, "stamp": stamp, "url": url,
                    "status": "CSV_MISSING", "sha256": actual, "timestamps_ms": [],
                }
            for member in csv_members:
                with archive.open(member) as stream:
                    for raw_line in stream:
                        fields = raw_line.decode("utf-8", errors="replace").strip().split(",")
                        if len(fields) < 12:
                            continue
                        try:
                            open_time_ms = int(fields[0])
                        except (ValueError, TypeError):
                            continue
                        if START_UTC.timestamp() * 1000 <= open_time_ms < END_EXCLUSIVE_UTC.timestamp() * 1000:
                            timestamps.append(open_time_ms)

        return {
            "period": period, "stamp": stamp, "url": url,
            "status": "CHECKSUM_VERIFIED", "sha256": actual,
            "archive_bytes": len(response.content), "bar_rows_in_window": len(timestamps),
            "timestamps_ms": timestamps,
        }
    except (requests.RequestException, zipfile.BadZipFile, OSError) as exc:
        return {
            "period": period, "stamp": stamp, "url": url,
            "status": "ERROR", "error_type": type(exc).__name__, "timestamps_ms": [],
        }



def probe_okx_avax() -> dict:
    """Check whether OKX exposes AVAX swap plus 30d hourly OI/funding history."""
    base = "https://www.okx.com"
    inst_id = "AVAX-USDT-SWAP"
    result = {
        "provider": "okx",
        "instrument_id": inst_id,
        "instrument_status": "NOT_TESTED",
        "open_interest_status": "NOT_TESTED",
        "funding_status": "NOT_TESTED",
        "open_interest_rows": 0,
        "open_interest_coverage_days": None,
        "open_interest_latest_age_minutes": None,
        "open_interest_max_gap_hours": None,
        "funding_rows": 0,
        "funding_coverage_days": None,
        "limitations": [],
    }
    try:
        response = requests.get(
            f"{base}/api/v5/public/instruments",
            params={"instType": "SWAP", "instId": inst_id},
            timeout=TIMEOUT,
        )
        payload = response.json()
        if response.status_code != 200 or payload.get("code") != "0":
            result["instrument_status"] = "API_ERROR"
            result["instrument_error"] = {
                "http_status": response.status_code,
                "code": payload.get("code"),
                "msg": payload.get("msg"),
            }
            return result
        instruments = payload.get("data") or []
        if not instruments:
            result["instrument_status"] = "NOT_LISTED"
            result["limitations"].append("OKX did not return the requested AVAX-USDT-SWAP instrument.")
            return result
        instrument = instruments[0]
        result["instrument_status"] = (
            "LIVE" if instrument.get("state") == "live" else f"NOT_LIVE:{instrument.get('state')}"
        )
        result["contract_metadata"] = {
            "instId": instrument.get("instId"),
            "ctType": instrument.get("ctType"),
            "settleCcy": instrument.get("settleCcy"),
            "ctVal": instrument.get("ctVal"),
            "ctValCcy": instrument.get("ctValCcy"),
            "state": instrument.get("state"),
        }
        if result["instrument_status"] != "LIVE":
            return result

        # Public OI history returns at most 100 rows per request.
        # The 1H endpoint retains up to 1,440 points; request 8 pages for 30 days.
        oi_by_ts = {}
        end_cursor = None
        pages = 0
        for _ in range(12):
            params = {"instId": inst_id, "period": "1H", "limit": "100"}
            if end_cursor is not None:
                params["end"] = str(end_cursor)
            oi_response = requests.get(
                f"{base}/api/v5/rubik/stat/contracts/open-interest-history",
                params=params,
                timeout=TIMEOUT,
            )
            oi_payload = oi_response.json()
            if oi_response.status_code != 200 or oi_payload.get("code") != "0":
                result["open_interest_status"] = "API_ERROR"
                result["open_interest_error"] = {
                    "http_status": oi_response.status_code,
                    "code": oi_payload.get("code"),
                    "msg": oi_payload.get("msg"),
                }
                break
            rows = oi_payload.get("data") or []
            if not rows:
                break
            pages += 1
            page_timestamps = []
            for row in rows:
                try:
                    if isinstance(row, dict):
                        ts = int(row.get("ts", row.get("timestamp")))
                        oi_value = float(row.get("oi", row.get("openInterestAmount")))
                    elif isinstance(row, list) and len(row) >= 2:
                        ts = int(row[0])
                        oi_value = float(row[1])
                    else:
                        continue
                except (TypeError, ValueError):
                    continue
                if ts > 0:
                    page_timestamps.append(ts)
                if oi_value > 0:
                    oi_by_ts[ts] = row
            if not page_timestamps:
                break
            oldest = min(page_timestamps)
            if oldest <= int((datetime.now(timezone.utc) - timedelta(days=30)).timestamp() * 1000):
                break
            end_cursor = oldest - 1
        oi_ts = sorted(oi_by_ts)
        result["open_interest_pages"] = pages
        result["open_interest_rows"] = len(oi_ts)
        if oi_ts:
            span_ms = oi_ts[-1] - oi_ts[0]
            result["open_interest_coverage_days"] = round(span_ms / 86_400_000, 4)
            result["open_interest_latest_age_minutes"] = round(
                (datetime.now(timezone.utc).timestamp() * 1000 - oi_ts[-1]) / 60_000, 2
            )
            gaps = [(right - left) / 3_600_000 for left, right in zip(oi_ts, oi_ts[1:])]
            result["open_interest_max_gap_hours"] = round(max(gaps), 4) if gaps else 0
            result["open_interest_status"] = (
                "PASS"
                if len(oi_ts) >= 720
                and result["open_interest_coverage_days"] >= 29.5
                and result["open_interest_latest_age_minutes"] <= 120
                and result["open_interest_max_gap_hours"] <= 2.0
                else "PARTIAL"
            )
        else:
            result["open_interest_status"] = result.get("open_interest_status", "UNAVAILABLE")

        funding_response = requests.get(
            f"{base}/api/v5/public/funding-rate-history",
            params={"instId": inst_id, "limit": "100"},
            timeout=TIMEOUT,
        )
        funding_payload = funding_response.json()
        if funding_response.status_code == 200 and funding_payload.get("code") == "0":
            funding_rows = funding_payload.get("data") or []
            funding_ts = sorted(
                int(row.get("fundingTime", row.get("ts")))
                for row in funding_rows
                if isinstance(row, dict) and row.get("fundingTime", row.get("ts"))
            )
            result["funding_rows"] = len(funding_ts)
            if funding_ts:
                result["funding_coverage_days"] = round(
                    (funding_ts[-1] - funding_ts[0]) / 86_400_000, 4
                )
            result["funding_status"] = (
                "PASS"
                if len(funding_ts) >= 90
                and result["funding_coverage_days"] is not None
                and result["funding_coverage_days"] >= 29.5
                else "PARTIAL"
            )
        else:
            result["funding_status"] = "API_ERROR"
            result["funding_error"] = {
                "http_status": funding_response.status_code,
                "code": funding_payload.get("code"),
                "msg": funding_payload.get("msg"),
            }
    except (requests.RequestException, ValueError, KeyError) as exc:
        result["probe_error"] = type(exc).__name__
        result["limitations"].append(str(exc)[:300])
    return result



def probe_okx_avax_ohlcv() -> dict:
    """Check full 2y 1H AVAX history through the public OKX history-candles endpoint."""
    base = "https://www.okx.com"
    inst_id = "AVAX-USDT-SWAP"
    start_ms = int(START_UTC.timestamp() * 1000)
    end_ms = int(END_EXCLUSIVE_UTC.timestamp() * 1000)
    by_ts = {}
    pages = 0
    errors = []
    after_cursor = None
    for _ in range(200):
        params = {"instId": inst_id, "bar": "1H", "limit": "100"}
        if after_cursor is not None:
            params["after"] = str(after_cursor)
        try:
            response = requests.get(
                f"{base}/api/v5/market/history-candles",
                params=params,
                timeout=TIMEOUT,
            )
            payload = response.json()
        except (requests.RequestException, ValueError) as exc:
            errors.append(type(exc).__name__)
            break
        if response.status_code != 200 or payload.get("code") != "0":
            errors.append(
                f"HTTP_{response.status_code}:OKX_{payload.get('code')}:{payload.get('msg')}"
            )
            break
        rows = payload.get("data") or []
        if not rows:
            break
        pages += 1
        page_timestamps = []
        for row in rows:
            if not isinstance(row, list) or len(row) < 6:
                continue
            try:
                ts = int(row[0])
                close_price = float(row[4])
                confirm = str(row[8]) if len(row) > 8 else "unknown"
            except (TypeError, ValueError):
                continue
            if start_ms <= ts < end_ms and close_price > 0:
                by_ts[ts] = {"close": close_price, "confirm": confirm}
            page_timestamps.append(ts)
        if not page_timestamps:
            break
        oldest = min(page_timestamps)
        if oldest <= start_ms:
            break
        after_cursor = oldest - 1
        time.sleep(0.12)

    expected = {
        start_ms + i * 3_600_000
        for i in range(EXPECTED_BARS)
    }
    observed = set(by_ts)
    missing = sorted(expected - observed)
    extra = sorted(observed - expected)
    ordered = sorted(observed)
    duplicates = 0
    max_gap_hours = max(
        ((right - left) / 3_600_000 for left, right in zip(ordered, ordered[1:])),
        default=0,
    )
    latest_age_minutes = (
        (datetime.now(timezone.utc).timestamp() * 1000 - ordered[-1]) / 60_000
        if ordered else None
    )
    status = (
        "PASS"
        if len(observed) == EXPECTED_BARS
        and not missing
        and not extra
        and max_gap_hours == 1
        and latest_age_minutes is not None
        and latest_age_minutes <= 120
        and not errors
        else "PARTIAL"
    )
    return {
        "provider": "okx",
        "instrument_id": inst_id,
        "interval": "1H",
        "window_start_utc": START_UTC.isoformat(),
        "window_end_exclusive_utc": END_EXCLUSIVE_UTC.isoformat(),
        "expected_bars": EXPECTED_BARS,
        "observed_unique_bars": len(observed),
        "coverage_pct": round(100.0 * len(observed) / EXPECTED_BARS, 4),
        "missing_bars": len(missing),
        "extra_timestamps": len(extra),
        "max_gap_hours": round(max_gap_hours, 4),
        "latest_age_minutes": round(latest_age_minutes, 2) if latest_age_minutes is not None else None,
        "pages": pages,
        "errors": errors,
        "status": status,
        "limitations": [
            "This is venue-specific OKX USDT-margined perpetual OHLCV.",
            "No data from another venue is stitched into this series.",
        ],
    }


def main() -> None:
    jobs = archive_jobs()
    with concurrent.futures.ThreadPoolExecutor(max_workers=MAX_WORKERS) as pool:
        file_results = list(pool.map(verify_archive, jobs))

    expected = {
        int((START_UTC + timedelta(hours=i)).timestamp() * 1000)
        for i in range(EXPECTED_BARS)
    }
    observed_list = [
        ts for item in file_results for ts in item.get("timestamps_ms", [])
    ]
    observed_set = set(observed_list)
    missing = sorted(expected - observed_set)
    extra = sorted(observed_set - expected)
    duplicates = len(observed_list) - len(observed_set)
    ordered = sorted(observed_set)
    max_gap_hours = max(
        ((right - left) // 3_600_000 for left, right in zip(ordered, ordered[1:])),
        default=0,
    )
    all_archives_verified = all(item["status"] == "CHECKSUM_VERIFIED" for item in file_results)
    history_pass = (
        all_archives_verified
        and len(observed_set) == EXPECTED_BARS
        and not missing
        and not extra
        and duplicates == 0
        and max_gap_hours == 1
    )

    okx_avax = probe_okx_avax()
    okx_avax_ohlcv = probe_okx_avax_ohlcv()
    output = {
        "okx_avax_ohlcv_probe": okx_avax_ohlcv,
        "schema_version": "1.0.0",
        "artifact_type": "binance_vision_usdm_1h_ohlcv_history_probe",
        "okx_avax_oi_funding_probe": okx_avax,
        "created_at_utc": datetime.now(timezone.utc).isoformat(),
        "provider": "binance_vision",
        "symbol": SYMBOL,
        "market_type": "USD_MARGined_LINEAR_PERPETUAL",
        "interval": INTERVAL,
        "window_start_utc": START_UTC.isoformat(),
        "window_end_exclusive_utc": END_EXCLUSIVE_UTC.isoformat(),
        "expected_bars": EXPECTED_BARS,
        "observed_unique_bars": len(observed_set),
        "coverage_pct": round(100.0 * len(observed_set) / EXPECTED_BARS, 4),
        "missing_bars": len(missing),
        "duplicate_rows": duplicates,
        "extra_timestamps": len(extra),
        "max_gap_hours": max_gap_hours,
        "archive_count": len(jobs),
        "verified_archive_count": sum(item["status"] == "CHECKSUM_VERIFIED" for item in file_results),
        "archive_results": [
            {k: v for k, v in item.items() if k != "timestamps_ms"}
            for item in file_results
        ],
        "missing_timestamp_examples_ms": missing[:20],
        "status": "PASS" if history_pass else "FAIL",
        "limitations": [
            "This is Binance-venue historical OHLCV, not a market-wide spot reference.",
            "Funding-rate archives were not evaluated in this probe.",
            "Open-interest metrics archives are excluded because their timestamp semantics changed and remain unverified.",
            "No exchange account, trading permission, API key, or order endpoint is used.",
        ],
    }

    Path("artifacts").mkdir(exist_ok=True)
    Path("artifacts/binance-vision-futures-probe.json").write_text(
        json.dumps(output, indent=2) + "\n", encoding="utf-8"
    )
    print(json.dumps({
        "status": output["status"],
        "archive_count": output["archive_count"],
        "verified_archive_count": output["verified_archive_count"],
        "expected_bars": EXPECTED_BARS,
        "observed_unique_bars": len(observed_set),
        "coverage_pct": output["coverage_pct"],
        "missing_bars": len(missing),
        "duplicate_rows": duplicates,
        "max_gap_hours": max_gap_hours,
        "okx_avax_instrument_status": okx_avax.get("instrument_status"),
        "okx_avax_ohlcv_status": okx_avax_ohlcv.get("status"),
        "okx_avax_ohlcv_rows": okx_avax_ohlcv.get("observed_unique_bars"),
        "okx_avax_open_interest_status": okx_avax.get("open_interest_status"),
        "okx_avax_open_interest_rows": okx_avax.get("open_interest_rows"),
        "okx_avax_funding_status": okx_avax.get("funding_status"),
    }, indent=2))
    if not history_pass:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
