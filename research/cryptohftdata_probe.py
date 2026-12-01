#!/usr/bin/env python3
"""Auxiliary live probe only. Never used by the C++ production pipeline.

Downloads hourly Parquet in memory, validates schemas/timestamps, and emits
metadata only. No raw market data or credentials are persisted.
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
USER_AGENT = "Trade-CFSS-Provider-Research-Probe/1.0"

SCHEMAS = {
    "mark_price": {
        "required": ("received_time", "event_time", "symbol", "mark_price", "index_price",
                     "funding_rate", "next_funding_time"),
        "time_column": "event_time",
    },
    "open_interest": {
        "required": ("received_time", "symbol", "sum_open_interest",
                     "sum_open_interest_value", "timestamp"),
        "time_column": "timestamp",
    },
    "trades": {
        "required": ("received_time", "event_time", "symbol", "trade_id", "price",
                     "quantity", "trade_time", "is_buyer_maker", "order_type"),
        "time_column": "trade_time",
    },
}

def utc_hour(dt: datetime) -> datetime:
    return dt.astimezone(timezone.utc).replace(minute=0, second=0, microsecond=0)

def latest_complete_hour(now: datetime | None = None) -> datetime:
    # Provider publishes an hour after close; 17 minutes is a conservative buffer.
    current = now or datetime.now(timezone.utc)
    return utc_hour(current - timedelta(minutes=17)) - timedelta(hours=1)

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
        req = urllib.request.Request(url, headers={
            "User-Agent": USER_AGENT,
            "Accept": "*/*",
        })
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
        required = SCHEMAS[data_type]["required"]
        missing = [name for name in required if name not in table.schema.names]
        if missing:
            raise RuntimeError("schema_missing:" + ",".join(missing))
        actual_symbols = sorted({
            str(x).upper() for x in table.column("symbol").to_pylist() if x is not None
        })
        if actual_symbols != [symbol]:
            raise RuntimeError(f"symbol_mismatch:{actual_symbols}")
        if table.num_rows <= 0:
            raise RuntimeError("empty_parquet_file")

        time_col = SCHEMAS[data_type]["time_column"]
        ts_values = [int(x) for x in table.column(time_col).to_pylist() if x is not None]
        receive_values = [int(x) for x in table.column("received_time").to_pylist() if x is not None]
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
            "required_null_counts": {
                name: table.column(name).null_count for name in required
            },
            "symbol_match": True,
            "event_timestamp_raw_min": min(ts_values) if ts_values else None,
            "event_timestamp_raw_max": max(ts_values) if ts_values else None,
            "received_timestamp_raw_min": min(receive_values) if receive_values else None,
            "received_timestamp_raw_max": max(receive_values) if receive_values else None,
            "raw_file_persisted": False,
            "content_length_header": headers.get("content-length"),
        }
        if data_type == "mark_price":
            funding = table.column("funding_rate").to_pylist()
            result["funding_rows"] = sum(1 for x in funding if x is not None)
        if data_type == "trades":
            ids = [int(x) for x in table.column("trade_id").to_pylist() if x is not None]
            ids_sorted = sorted(ids)
            result["trade_id_duplicates"] = len(ids_sorted) - len(set(ids_sorted))
            result["trade_id_gap_count"] = sum(
                1 for a, b in zip(ids_sorted, ids_sorted[1:]) if b > a + 1
            )
            order_types = table.column("order_type").to_pylist()
            result["non_market_or_na_rows"] = sum(1 for x in order_types if x == "NA")
        return result

def main() -> int:
    root = Path(__file__).resolve().parents[1]
    universe = json.loads((root / "config" / "universe.json").read_text(encoding="utf-8"))
    targets = [str(x).upper() for x in universe["symbols"]]
    latest = latest_complete_hour()
    hours = [latest - timedelta(hours=i) for i in reversed(range(24))]
    client = Client()

    report: dict[str, Any] = {
        "schema_version": "1.0.0",
        "artifact_type": "cryptohftdata_provider_live_probe_v1",
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "provider_id": "cryptohftdata",
        "access_mode": "ANONYMOUS_PUBLIC_REST_NO_KEY",
        "free_tier": "DOCUMENTED_FREE_60_FILES_PER_MINUTE_PER_IP",
        "exchange_id": EXCHANGE,
        "target_symbols": targets,
        "latest_complete_hour_utc": latest.isoformat(),
        "historical_window_hours": 24,
        "history_start_published": "2025-06-28",
        "license_status": "DOCUMENTED_PERSONAL_AND_INTERNAL_USE_ONLY_NO_RAW_DATA_REDISTRIBUTION",
        "geography_status": "NO_EXPLICIT_COUNTRY_RESTRICTION_FOUND_IN_REVIEWED_TERMS; NOT_PROVIDER_CONFIRMED",
        "raw_data_persisted": False,
        "production_eligible": False,
        "discovery": {},
        "files": [],
        "coverage": {},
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

    # 24h OI and mark-price coverage for all nine assets.
    for data_type in ("mark_price", "open_interest"):
        for symbol in targets:
            symbol_files = []
            if symbol not in available.get(data_type, set()):
                report["coverage"][f"{symbol}:{data_type}"] = {
                    "expected_hours": 24, "available_hours": 0,
                    "coverage_ratio": 0.0, "status": "SYMBOL_NOT_COVERED",
                }
                continue
            for hour in hours:
                try:
                    item = client.file(symbol, data_type, hour)
                    item["status"] = "PASS"
                    symbol_files.append(item)
                    report["files"].append(item)
                except FileNotFoundError:
                    item = {"symbol": symbol, "data_type": data_type,
                            "hour_start_utc": hour.isoformat(),
                            "source_path": f"{EXCHANGE}/{hour:%Y-%m-%d}/{hour:%H}/{symbol}_{data_type}.parquet",
                            "status": "NOT_FOUND", "raw_file_persisted": False}
                    report["files"].append(item)
                except Exception as exc:
                    item = {"symbol": symbol, "data_type": data_type,
                            "hour_start_utc": hour.isoformat(),
                            "status": "FAILED", "error": str(exc)[:240],
                            "raw_file_persisted": False}
                    report["files"].append(item)
            found = len(symbol_files)
            ratio = found / 24.0
            report["coverage"][f"{symbol}:{data_type}"] = {
                "expected_hours": 24,
                "available_hours": found,
                "coverage_ratio": round(ratio, 6),
                "missing_or_failed_hours": [
                    x["hour_start_utc"] for x in report["files"]
                    if x.get("symbol") == symbol and x.get("data_type") == data_type
                    and x.get("status") != "PASS"
                ],
                "status": "PASS" if found == 24 else "DEGRADED",
            }

    # Latest-hour tick trades: tests the source's trade schema and OHLCV feasibility.
    for symbol in targets:
        if symbol not in available.get("trades", set()):
            report["files"].append({"symbol": symbol, "data_type": "trades",
                                    "hour_start_utc": latest.isoformat(),
                                    "status": "SYMBOL_NOT_COVERED",
                                    "raw_file_persisted": False})
            continue
        try:
            item = client.file(symbol, "trades", latest)
            item["status"] = "PASS"
            report["files"].append(item)
        except Exception as exc:
            report["files"].append({"symbol": symbol, "data_type": "trades",
                                    "hour_start_utc": latest.isoformat(),
                                    "status": "FAILED", "error": str(exc)[:240],
                                    "raw_file_persisted": False})

    valid_files = sum(1 for x in report["files"] if x.get("status") == "PASS")
    failed_files = sum(1 for x in report["files"] if x.get("status") == "FAILED")
    missing_files = sum(1 for x in report["files"] if x.get("status") == "NOT_FOUND")
    report["valid_files"] = valid_files
    report["failed_files"] = failed_files
    report["not_found_files"] = missing_files
    report["request_count"] = client.requests
    report["status"] = "PASS" if valid_files > 0 and failed_files == 0 else "DEGRADED"
    report["interpretation"] = (
        "Live archive probe only. 24h file availability is not proof of continuous event completeness. "
        "Trade-derived OHLCV requires timestamp normalization, trade-ID gap detection, and bar-level quality gates. "
        "The provider is not production-qualified by this probe."
    )
    output = Path("cryptohftdata-provider-probe.json")
    output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({
        "status": report["status"],
        "valid_files": valid_files,
        "failed_files": failed_files,
        "not_found_files": missing_files,
        "request_count": client.requests,
        "output": str(output),
    }, ensure_ascii=False))
    return 0 if valid_files > 0 else 1

if __name__ == "__main__":
    raise SystemExit(main())
