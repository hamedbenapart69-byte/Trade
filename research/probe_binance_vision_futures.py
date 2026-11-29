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

    output = {
        "schema_version": "1.0.0",
        "artifact_type": "binance_vision_usdm_1h_ohlcv_history_probe",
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
    }, indent=2))
    if not history_pass:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
