#!/usr/bin/env python3
"""Auxiliary live probe only; never used by the C++ production pipeline.

Downloads hourly Parquet in memory, checks schemas and data-quality metadata,
and emits metadata only. No raw market data or credentials are persisted.
"""
from __future__ import annotations

import hashlib
import json
import time
import urllib.error
import urllib.parse
import urllib.request
from datetime import datetime, timedelta, timezone
from pathlib import Path
from typing import Any

import pyarrow as pa
import pyarrow.parquet as pq

BASE = "https://api.cryptohftdata.com/v1"
EXCHANGE = "binance_futures"
MIN_INTERVAL_SECONDS = 1.05
MAX_FILE_BYTES = 128 * 1024 * 1024
USER_AGENT = "Trade-CFSS-Provider-Research-Probe/2.0"

SCHEMAS = {
    "mark_price": {
        "required": ("received_time", "event_time", "symbol", "mark_price",
                     "index_price", "funding_rate", "next_funding_time"),
        "critical_non_null": ("received_time", "event_time", "symbol"),
        "time_column": "event_time",
    },
    "open_interest": {
        "required": ("received_time", "symbol", "sum_open_interest",
                     "sum_open_interest_value", "timestamp"),
        "critical_non_null": ("received_time", "symbol", "timestamp"),
        "time_column": "timestamp",
    },
    "trades": {
        "required": ("received_time", "event_time", "symbol", "trade_id", "price",
                     "quantity", "trade_time", "is_buyer_maker", "order_type"),
        "critical_non_null": ("received_time", "event_time", "symbol", "trade_id",
                              "price", "quantity", "trade_time", "is_buyer_maker",
                              "order_type"),
        "time_column": "trade_time",
    },
}

def utc_hour(dt: datetime) -> datetime:
    return dt.astimezone(timezone.utc).replace(minute=0, second=0, microsecond=0)

def latest_complete_hour(now: datetime | None = None) -> datetime:
    # Conservative 17-minute publication/safety buffer.
    current = now or datetime.now(timezone.utc)
    return utc_hour(current - timedelta(minutes=17)) - timedelta(hours=1)

def normalize_ms(value: int) -> int:
    value = int(value)
    if value >= 10**15:      # nanoseconds
        return value // 1_000_000
    if value >= 10**12:      # milliseconds
        return value
    if value >= 10**9:       # seconds
        return value * 1000
    return value

class Client:
    def __init__(self) -> None:
        self.last_request = 0.0
        self.requests = 0

    def get(self, endpoint: str, params: dict[str, str], *, download: bool = False) -> tuple[bytes, dict[str, str]]:
        if download:
            wait = MIN_INTERVAL_SECONDS - (time.monotonic() - self.last_request)
            if wait > 0:
                time.sleep(wait)
        query = urllib.parse.urlencode(params)
        url = f"{BASE}/{endpoint.lstrip('/')}?{query}"
        req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT, "Accept": "*/*"})
        self.last_request = time.monotonic()
        self.requests += 1
        for attempt in range(4):
            try:
                with urllib.request.urlopen(req, timeout=35) as response:
                    body = response.read(MAX_FILE_BYTES + 1 if download else 4 * 1024 * 1024)
                    headers = {k.lower(): v for k, v in response.headers.items()}
                    if download and len(body) > MAX_FILE_BYTES:
                        raise RuntimeError("file_exceeds_128mb")
                    return body, headers
            except urllib.error.HTTPError as exc:
                if exc.code == 404:
                    raise FileNotFoundError("provider_file_not_found") from exc
                if exc.code == 429 and attempt < 3:
                    retry = exc.headers.get("Retry-After", "5")
                    try:
                        delay = max(1.0, min(60.0, float(retry)))
                    except ValueError:
                        delay = 5.0
                    time.sleep(delay)
                    continue
                raise RuntimeError(f"provider_http_{exc.code}") from exc
            except (TimeoutError, urllib.error.URLError) as exc:
                if attempt == 3:
                    raise RuntimeError(f"provider_network_{type(exc).__name__}") from exc
                time.sleep(1.0 + attempt)
        raise RuntimeError("provider_retry_exhausted")

    def symbols(self, data_type: str) -> set[str]:
        body, _ = self.get("symbols", {"exchange": EXCHANGE, "data_type": data_type})
        payload = json.loads(body.decode("utf-8"))
        symbols = payload.get("symbols") if isinstance(payload, dict) else None
        if not isinstance(symbols, list) or not all(isinstance(x, str) for x in symbols):
            raise RuntimeError(f"invalid_symbols_schema:{data_type}")
        return {x.upper() for x in symbols}

    def file(self, symbol: str, data_type: str, hour: datetime) -> dict[str, Any]:
        path = f"{EXCHANGE}/{hour:%Y-%m-%d}/{hour:%H}/{symbol}_{data_type}.parquet"
        body, headers = self.get("download", {"file": path}, download=True)
        if not body.startswith(b"PAR1") or len(body) < 12:
            raise RuntimeError("not_a_valid_parquet_container")
        table = pq.ParquetFile(pa.BufferReader(body)).read(use_threads=False)
        spec = SCHEMAS[data_type]
        required = spec["required"]
        missing = [name for name in required if name not in table.schema.names]
        if missing:
            raise RuntimeError("schema_missing:" + ",".join(missing))
        actual_symbols = sorted({str(x).upper() for x in table.column("symbol").to_pylist() if x is not None})
        if actual_symbols != [symbol]:
            raise RuntimeError(f"symbol_mismatch:{actual_symbols}")
        if table.num_rows <= 0:
            raise RuntimeError("empty_parquet_file")

        null_counts = {name: int(table.column(name).null_count) for name in required}
        critical_nulls = {name: null_counts[name] for name in spec["critical_non_null"]}
        if any(critical_nulls.values()):
            raise RuntimeError("critical_nulls:" + json.dumps(critical_nulls, sort_keys=True))

        time_values = [normalize_ms(int(x)) for x in table.column(spec["time_column"]).to_pylist() if x is not None]
        receive_values = [normalize_ms(int(x)) for x in table.column("received_time").to_pylist() if x is not None]
        sorted_times = sorted(time_values)
        deltas = [b - a for a, b in zip(sorted_times, sorted_times[1:])]
        result: dict[str, Any] = {
            "symbol": symbol,
            "data_type": data_type,
            "hour_start_utc": hour.isoformat(),
            "source_path": path,
            "http_status": 200,
            "bytes": len(body),
            "sha256": hashlib.sha256(body).hexdigest(),
            "row_count": table.num_rows,
            "columns": table.schema.names,
            "required_null_counts": null_counts,
            "critical_null_counts": critical_nulls,
            "event_timestamp_min_ms": min(time_values) if time_values else None,
            "event_timestamp_max_ms": max(time_values) if time_values else None,
            "event_timestamp_duplicate_count": len(sorted_times) - len(set(sorted_times)),
            "max_event_gap_ms": max(deltas) if deltas else 0,
            "event_gap_count_gt_5s": sum(1 for x in deltas if x > 5000),
            "event_gap_count_gt_60s": sum(1 for x in deltas if x > 60000),
            "received_timestamp_min_ms": min(receive_values) if receive_values else None,
            "received_timestamp_max_ms": max(receive_values) if receive_values else None,
            "raw_file_persisted": False,
            "content_length_header": headers.get("content-length"),
            "status": "PASS",
        }

        if data_type == "mark_price":
            funding = table.column("funding_rate").to_pylist()
            result["funding_rows"] = sum(1 for x in funding if x is not None)
            result["funding_semantics"] = "CURRENT_ESTIMATED_RATE_NOT_SETTLED_FUNDING"

        if data_type == "open_interest":
            timestamps = [normalize_ms(int(x)) for x in table.column("timestamp").to_pylist() if x is not None]
            ages = [
                recv - snap for recv, snap in zip(receive_values, timestamps)
                if recv is not None and snap is not None
            ]
            result["snapshot_age_min_ms"] = min(ages) if ages else None
            result["snapshot_age_max_ms"] = max(ages) if ages else None
            result["snapshot_age_gt_30m_count"] = sum(1 for x in ages if x > 1_800_000)
            result["_internal_snapshot_timestamps"] = timestamps

        if data_type == "trades":
            ids = [int(x) for x in table.column("trade_id").to_pylist() if x is not None]
            ids_sorted = sorted(ids)
            order_types = table.column("order_type").to_pylist()
            prices = table.column("price").to_pylist()
            quantities = table.column("quantity").to_pylist()
            na_indexes = [i for i, x in enumerate(order_types) if x == "NA"]
            market_indexes = [i for i, x in enumerate(order_types) if x != "NA"]
            result["order_type_counts"] = {
                str(kind): order_types.count(kind) for kind in set(order_types)
            }
            result["zero_price_or_quantity_by_order_type"] = {
                str(kind): sum(
                    1 for i, value in enumerate(order_types)
                    if value == kind and (
                        str(prices[i]) in ("0", "0.0", "0.00000000") or
                        str(quantities[i]) in ("0", "0.0", "0.00000000")
                    )
                )
                for kind in set(order_types)
            }
            result["trade_id_duplicates"] = len(ids_sorted) - len(set(ids_sorted))
            result["trade_id_gap_count"] = sum(1 for a, b in zip(ids_sorted, ids_sorted[1:]) if b > a + 1)
            result["order_type_na_rows"] = len(na_indexes)
            result["na_rows_with_nonzero_price_or_qty"] = sum(
                1 for i in na_indexes if str(prices[i]) not in ("0", "0.0", "0.00000000") or
                str(quantities[i]) not in ("0", "0.0", "0.00000000")
            )
            result["market_rows_with_zero_price_or_qty"] = sum(
                1 for i in market_indexes if str(prices[i]) in ("0", "0.0", "0.00000000") or
                str(quantities[i]) in ("0", "0.0", "0.00000000")
            )
            result["_internal_first_trade_id"] = min(ids_sorted) if ids_sorted else None
            result["_internal_last_trade_id"] = max(ids_sorted) if ids_sorted else None
        return result

def main() -> int:
    root = Path(__file__).resolve().parents[1]
    universe = json.loads((root / "config" / "universe.json").read_text(encoding="utf-8"))
    targets = [str(x).upper() for x in universe["symbols"]]
    latest = latest_complete_hour()
    hours = [latest - timedelta(hours=i) for i in reversed(range(24))]
    trade_history_symbols = targets
    client = Client()

    report: dict[str, Any] = {
        "schema_version": "1.2.0",
        "artifact_type": "cryptohftdata_provider_live_probe_v2",
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "provider_id": "cryptohftdata",
        "access_mode": "ANONYMOUS_PUBLIC_REST_NO_KEY",
        "free_tier": "DOCUMENTED_FREE_60_FILES_PER_MINUTE_PER_IP",
        "exchange_id": EXCHANGE,
        "target_symbols": targets,
        "latest_complete_hour_utc": latest.isoformat(),
        "historical_window_hours": 24,
        "trade_continuity_scope": "ALL_NINE_PRODUCTION_ASSETS",
        "history_start_published": "2025-06-28",
        "license_status": "PERSONAL_INTERNAL_USE_DOCUMENTED; PRIVATE_TELEGRAM_DERIVED_SIGNAL_SCOPE_UNRESOLVED",
        "geography_status": "NO_EXPLICIT_COUNTRY_RESTRICTION_FOUND_IN_REVIEWED_TERMS; NOT_PROVIDER_CONFIRMED",
        "funding_semantics": {
            "field": "funding_rate",
            "meaning": "current estimated funding rate per funding period, repeated in mark-price updates",
            "settled_funding_history": "UNAVAILABLE_FROM_THIS_FIELD",
            "label": "PROXY",
        },
        "known_provider_gaps": {
            "binance_futures_mark_price": "documented 1-2 minute gaps around hh:02-hh:05 in most hours since mid-August 2026; unrecoverable",
            "binance_futures_open_interest": "older snapshots may be repeated in later hourly files; deduplicate by (symbol,timestamp); full historical cleanup planned",
            "binance_futures_trades": "short gaps around daily reconnect; detect using consecutive trade IDs; order_type=NA rows have zero price/quantity and must be excluded from OHLCV/volume but retained for ID continuity",
        },
        "raw_data_persisted": False,
        "production_eligible": False,
        "discovery": {},
        "files": [],
        "coverage": {},
        "open_interest_deduplication": {},
        "trade_continuity": {},
        "request_count": 0,
        "errors": [],
    }

    available: dict[str, set[str]] = {}
    for data_type in SCHEMAS:
        try:
            available[data_type] = client.symbols(data_type)
            report["discovery"][data_type] = {
                "status": "VERIFIED_LIVE",
                "symbol_count": len(available[data_type]),
                "target_symbols_present": [s for s in targets if s in available[data_type]],
                "target_symbols_missing": [s for s in targets if s not in available[data_type]],
            }
        except Exception as exc:
            available[data_type] = set()
            report["discovery"][data_type] = {"status": "FAILED", "error": str(exc)[:240]}

    # 24h mark-price and OI coverage for all nine symbols.
    for data_type in ("mark_price", "open_interest"):
        for symbol in targets:
            if symbol not in available.get(data_type, set()):
                report["coverage"][f"{symbol}:{data_type}"] = {
                    "expected_hours": 24, "available_hours": 0,
                    "coverage_ratio": 0.0, "status": "SYMBOL_NOT_COVERED",
                }
                continue
            valid = 0
            missing_or_failed = []
            for hour in hours:
                try:
                    item = client.file(symbol, data_type, hour)
                    report["files"].append(item)
                    valid += 1
                except FileNotFoundError:
                    missing_or_failed.append(hour.isoformat())
                    report["files"].append({
                        "symbol": symbol, "data_type": data_type,
                        "hour_start_utc": hour.isoformat(),
                        "status": "NOT_FOUND", "raw_file_persisted": False,
                    })
                except Exception as exc:
                    missing_or_failed.append(hour.isoformat())
                    report["files"].append({
                        "symbol": symbol, "data_type": data_type,
                        "hour_start_utc": hour.isoformat(),
                        "status": "FAILED", "error": str(exc)[:240],
                        "raw_file_persisted": False,
                    })
            report["coverage"][f"{symbol}:{data_type}"] = {
                "expected_hours": 24,
                "available_hours": valid,
                "coverage_ratio": round(valid / 24.0, 6),
                "missing_or_failed_hours": missing_or_failed,
                "status": "PASS" if valid == 24 else "DEGRADED",
            }

    # 24h trade-ID continuity for BTC/ETH; latest-hour schema probe for the other seven.
    for symbol in targets:
        trade_hours = hours if symbol in trade_history_symbols else [latest]
        if symbol not in available.get("trades", set()):
            report["coverage"][f"{symbol}:trades"] = {
                "expected_hours": len(trade_hours), "available_hours": 0,
                "coverage_ratio": 0.0, "status": "SYMBOL_NOT_COVERED",
            }
            continue
        valid = 0
        missing_or_failed = []
        for hour in trade_hours:
            try:
                item = client.file(symbol, "trades", hour)
                report["files"].append(item)
                valid += 1
            except FileNotFoundError:
                missing_or_failed.append(hour.isoformat())
                report["files"].append({
                    "symbol": symbol, "data_type": "trades",
                    "hour_start_utc": hour.isoformat(),
                    "status": "NOT_FOUND", "raw_file_persisted": False,
                })
            except Exception as exc:
                missing_or_failed.append(hour.isoformat())
                report["files"].append({
                    "symbol": symbol, "data_type": "trades",
                    "hour_start_utc": hour.isoformat(),
                    "status": "FAILED", "error": str(exc)[:240],
                    "raw_file_persisted": False,
                })
        report["coverage"][f"{symbol}:trades"] = {
            "expected_hours": len(trade_hours),
            "available_hours": valid,
            "coverage_ratio": round(valid / float(len(trade_hours)), 6),
            "missing_or_failed_hours": missing_or_failed,
            "status": "PASS" if valid == len(trade_hours) else "DEGRADED",
        }

    # OI files can contain duplicate snapshots across hour partitions. Count them,
    # then discard exact timestamps from the public artifact; the C++ adapter will deduplicate.
    for symbol in targets:
        entries = [x for x in report["files"] if x.get("symbol") == symbol and
                   x.get("data_type") == "open_interest" and x.get("status") == "PASS"]
        timestamps = []
        for entry in entries:
            timestamps.extend(entry.pop("_internal_snapshot_timestamps", []))
        report["open_interest_deduplication"][symbol] = {
            "snapshot_rows": len(timestamps),
            "unique_snapshot_timestamps": len(set(timestamps)),
            "duplicate_snapshot_count": len(timestamps) - len(set(timestamps)),
            "dedupe_key": "(symbol,timestamp)",
        }

    # Compare consecutive Binance trade-ID ranges across adjacent hours.
    for symbol in trade_history_symbols:
        entries = sorted(
            [x for x in report["files"] if x.get("symbol") == symbol and
             x.get("data_type") == "trades" and x.get("status") == "PASS"],
            key=lambda x: x["hour_start_utc"],
        )
        cross_gaps = 0
        overlaps = 0
        adjacent_pairs = 0
        previous = None
        for entry in entries:
            first_id = entry.pop("_internal_first_trade_id", None)
            last_id = entry.pop("_internal_last_trade_id", None)
            if previous is not None and first_id is not None and last_id is not None:
                prev_hour = datetime.fromisoformat(previous["hour_start_utc"])
                curr_hour = datetime.fromisoformat(entry["hour_start_utc"])
                if curr_hour - prev_hour == timedelta(hours=1):
                    adjacent_pairs += 1
                    gap = first_id - previous["last_id"] - 1
                    if gap > 0:
                        cross_gaps += gap
                        entry["cross_hour_trade_id_gap_count"] = gap
                    elif gap < 0:
                        overlaps += abs(gap)
                        entry["cross_hour_trade_id_overlap_count"] = abs(gap)
            previous = {"hour_start_utc": entry["hour_start_utc"], "last_id": last_id}
        # Remove private ID fields from any remaining trade artifacts.
        for entry in entries:
            entry.pop("_internal_first_trade_id", None)
            entry.pop("_internal_last_trade_id", None)
        report["trade_continuity"][symbol] = {
            "adjacent_hour_pairs_checked": adjacent_pairs,
            "cross_hour_missing_trade_ids": cross_gaps,
            "cross_hour_overlapping_trade_ids": overlaps,
            "within_hour_gap_count": sum(x.get("trade_id_gap_count", 0) for x in entries),
            "within_hour_duplicate_count": sum(x.get("trade_id_duplicates", 0) for x in entries),
            "status": "PASS" if cross_gaps == 0 and overlaps == 0 and
                      sum(x.get("trade_id_gap_count", 0) for x in entries) == 0 else "DEGRADED",
        }

    # Remove all private internal fields before writing the public diagnostic artifact.
    for entry in report["files"]:
        for key in ("_internal_snapshot_timestamps", "_internal_first_trade_id", "_internal_last_trade_id"):
            entry.pop(key, None)

    valid_files = sum(1 for x in report["files"] if x.get("status") == "PASS")
    failed_files = sum(1 for x in report["files"] if x.get("status") == "FAILED")
    missing_files = sum(1 for x in report["files"] if x.get("status") == "NOT_FOUND")
    expected_files = 24 * len(targets) * 2 + 24 * len(trade_history_symbols) + (len(targets) - len(trade_history_symbols))
    report["expected_files"] = expected_files
    report["valid_files"] = valid_files
    report["failed_files"] = failed_files
    report["not_found_files"] = missing_files
    report["request_count"] = client.requests
    report["archive_coverage_status"] = "PASS" if valid_files == expected_files and failed_files == 0 and missing_files == 0 else "DEGRADED"

    mark_files = [x for x in report["files"] if x.get("data_type") == "mark_price" and x.get("status") == "PASS"]
    oi_files = [x for x in report["files"] if x.get("data_type") == "open_interest" and x.get("status") == "PASS"]
    trade_files = [x for x in report["files"] if x.get("data_type") == "trades" and x.get("status") == "PASS"]
    data_quality_flags = []
    if any(x.get("event_gap_count_gt_60s", 0) > 0 for x in mark_files):
        data_quality_flags.append("MARK_PRICE_GAP_GT_60S")
    if any(x.get("event_timestamp_duplicate_count", 0) > 0 for x in mark_files):
        data_quality_flags.append("MARK_PRICE_DUPLICATE_TIMESTAMPS")
    if any(x.get("duplicate_snapshot_count", 0) > 0 for x in report["open_interest_deduplication"].values()):
        data_quality_flags.append("OPEN_INTEREST_DUPLICATE_SNAPSHOTS")
    if any(x.get("snapshot_age_gt_30m_count", 0) > 0 for x in oi_files):
        data_quality_flags.append("OPEN_INTEREST_SNAPSHOTS_OLDER_THAN_30M")
    if any(x.get("required_null_counts", {}).get("mark_price", 0) > 0 or
           x.get("required_null_counts", {}).get("index_price", 0) > 0 for x in mark_files):
        data_quality_flags.append("MARK_PRICE_OR_INDEX_PRICE_NULLS")
    if any(x.get("required_null_counts", {}).get("sum_open_interest", 0) > 0 for x in oi_files):
        data_quality_flags.append("OPEN_INTEREST_QUANTITY_NULLS")
    if any(x.get("required_null_counts", {}).get("sum_open_interest_value", 0) > 0 for x in oi_files):
        data_quality_flags.append("OPEN_INTEREST_NOTIONAL_NULLS")
    if any(x.get("trade_id_gap_count", 0) > 0 or x.get("trade_id_duplicates", 0) > 0 or
           x.get("na_rows_with_nonzero_price_or_qty", 0) > 0 or
           x.get("market_rows_with_zero_price_or_qty", 0) > 0 for x in trade_files):
        data_quality_flags.append("TRADE_ROW_OR_TRADE_ID_QUALITY_ISSUE")
    if any(x.get("cross_hour_trade_id_gap_count", 0) > 0 or
           x.get("cross_hour_trade_id_overlap_count", 0) > 0 for x in trade_files):
        data_quality_flags.append("CROSS_HOUR_TRADE_ID_CONTINUITY_ISSUE")
    if report["archive_coverage_status"] != "PASS":
        data_quality_flags.append("ARCHIVE_HOUR_COVERAGE_INCOMPLETE")
    report["data_quality_flags"] = data_quality_flags
    report["data_quality_status"] = "DEGRADED" if data_quality_flags else "PASS"
    report["status"] = report["archive_coverage_status"]
    report["interpretation"] = (
        "Anonymous live archive probe only. Full file availability is not proof of event completeness. "
        "Funding is a current estimated rate, not settled funding history. OI snapshots must be deduplicated "
        "by symbol/timestamp and aligned by snapshot timestamp, not file path. Mark-price gaps and trade-ID "
        "gaps must be treated as data-quality exclusions. Production and private Telegram licensing scope "
        "remain unresolved."
    )
    output = Path("cryptohftdata-provider-probe.json")
    output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({
        "archive_coverage_status": report["archive_coverage_status"],
        "data_quality_status": report["data_quality_status"],
        "valid_files": valid_files,
        "expected_files": expected_files,
        "failed_files": failed_files,
        "not_found_files": missing_files,
        "request_count": client.requests,
        "oi_duplicate_snapshots": sum(x.get("duplicate_snapshot_count", 0) for x in report["open_interest_deduplication"].values()),
        "trade_continuity": report["trade_continuity"],
        "output": str(output),
    }, ensure_ascii=False))
    return 0 if report["archive_coverage_status"] == "PASS" else 1

if __name__ == "__main__":
    raise SystemExit(main())
