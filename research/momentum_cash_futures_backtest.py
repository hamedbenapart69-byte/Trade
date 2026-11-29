"""Futures-data validation of the fixed-universe Momentum + Cash weekly strategy.

Research-only USD-M perpetual test. Uses Binance Vision daily futures klines and
historical funding-rate archives; verifies every archive SHA-256 checksum.
BTC is a regime benchmark, never tradable.
"""
from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor, as_completed
from datetime import date, datetime, timedelta, timezone
from hashlib import sha256
from io import BytesIO
from pathlib import Path
from statistics import NormalDist
from zipfile import ZipFile
import json
import math
import re
import time

import numpy as np
import pandas as pd
import requests

from momentum_cash_backtest import (
    ASSETS as _SPOT_PROXY_ASSETS, BTC, MIN_ELIGIBLE_ASSETS, TOP_N, WARMUP_OBSERVATIONS,
    ROUND_TRIP_COST, WEEKS_PER_YEAR, add_features, zscore, metrics, month_range, month_of,
)

# سبد مجاز مالک پروژه؛ BTC فقط معیار رژیم است و هرگز دارایی قابل معامله نیست.
ASSETS = ("ETHUSDT", "SOLUSDT", "BNBUSDT", "XRPUSDT",
          "DOGEUSDT", "ADAUSDT", "LINKUSDT", "AVAXUSDT")

BASE = "https://data.binance.vision/data/futures/um"
SCAN_START = "2019-01"
TIMEOUT = (12, 45)
MAX_WORKERS = 24
GAP_TOLERANCE_HOURS = 0.35


def json_default(value):
    if isinstance(value, pd.Timestamp):
        return value.isoformat()
    if isinstance(value, np.integer):
        return int(value)
    if isinstance(value, np.floating):
        return float(value)
    if isinstance(value, np.bool_):
        return bool(value)
    if isinstance(value, np.ndarray):
        return value.tolist()
    raise TypeError(f"unsupported_json_type:{type(value).__name__}")


def archive_url(kind: str, symbol: str, month: str) -> str:
    if kind == "klines":
        return f"{BASE}/monthly/klines/{symbol}/1d/{symbol}-1d-{month}.zip"
    if kind == "funding_rate":
        return f"{BASE}/monthly/fundingRate/{symbol}/{symbol}-fundingRate-{month}.zip"
    raise ValueError(f"unknown archive kind: {kind}")


def head_exists(url: str) -> bool:
    for attempt in range(3):
        try:
            response = requests.head(url, timeout=TIMEOUT, allow_redirects=True)
            if response.status_code == 404:
                return False
            return response.status_code == 200
        except requests.RequestException:
            if attempt == 2:
                return False
            time.sleep(0.5 * (attempt + 1))
    return False


def first_archive_month(symbol: str, kind: str, months: list[str]) -> str:
    for month in months:
        if head_exists(archive_url(kind, symbol, month)):
            return month
    raise RuntimeError(f"D1_ARCHIVE_NOT_FOUND: {kind}:{symbol}")


def fetch_verified_archive(symbol: str, kind: str, month: str) -> tuple[bytes, str]:
    url = archive_url(kind, symbol, month)
    last_error = None
    for attempt in range(4):
        try:
            response = requests.get(url, timeout=TIMEOUT)
            if response.status_code == 404:
                raise RuntimeError(f"D1_DATA_GAP: missing {kind} archive {symbol} {month}")
            response.raise_for_status()
            checksum_response = requests.get(url + ".CHECKSUM", timeout=TIMEOUT)
            checksum_response.raise_for_status()
            match = re.search(r"\b([a-fA-F0-9]{64})\b", checksum_response.text)
            if not match:
                raise RuntimeError(f"D1_CHECKSUM_MISSING: {kind}:{symbol}:{month}")
            expected = match.group(1).lower()
            actual = sha256(response.content).hexdigest()
            if actual != expected:
                raise RuntimeError(f"D1_CHECKSUM_MISMATCH: {kind}:{symbol}:{month}")
            return response.content, actual
        except RuntimeError:
            raise
        except requests.RequestException as exc:
            last_error = exc
            if attempt == 3:
                break
            time.sleep(1.0 * (attempt + 1))
    raise RuntimeError(f"D1_DOWNLOAD_FAILED: {kind}:{symbol}:{month}:{type(last_error).__name__}")


def csv_from_zip(payload: bytes, label: str) -> pd.DataFrame:
    with ZipFile(BytesIO(payload)) as archive:
        csvs = [name for name in archive.namelist() if name.lower().endswith(".csv")]
        if len(csvs) != 1:
            raise RuntimeError(f"D1_ARCHIVE_LAYOUT_INVALID: {label}:{csvs}")
        with archive.open(csvs[0]) as stream:
            frame = pd.read_csv(stream)
    if frame.empty:
        raise RuntimeError(f"D1_EMPTY_ARCHIVE: {label}")
    return frame


def raw_csv_from_zip(payload: bytes, label: str) -> bytes:
    with ZipFile(BytesIO(payload)) as archive:
        csvs = [name for name in archive.namelist() if name.lower().endswith(".csv")]
        if len(csvs) != 1:
            raise RuntimeError(f"D1_ARCHIVE_LAYOUT_INVALID: {label}:{csvs}")
        return archive.read(csvs[0])


def parse_kline_archive(payload: bytes, label: str) -> pd.DataFrame:
    raw = raw_csv_from_zip(payload, label)
    headered = pd.read_csv(BytesIO(raw))
    required = {"open_time", "open", "high", "low", "close", "volume", "quote_volume"}
    if required.issubset(headered.columns):
        frame = headered.rename(columns={"quote_volume": "quote_asset_volume", "count": "number_of_trades"})
        layout = "HEADERED_STANDARD"
    else:
        raw_frame = pd.read_csv(BytesIO(raw), header=None)
        if raw_frame.shape[1] != 12:
            raise RuntimeError(f"D1_KLINE_COLUMN_COUNT_INVALID: {label}:{raw_frame.shape[1]}")
        numeric = raw_frame.apply(pd.to_numeric, errors="coerce")
        # Some early USD-M monthly archives are headerless and use a legacy
        # field order: ignore, trades, open_time, close_time, taker-buy quote,
        # taker-buy base, quote volume, base volume, low, open, close, high.
        legacy_open_time = numeric.iloc[:, 2]
        legacy_close_time = numeric.iloc[:, 3]
        legacy_delta = legacy_close_time - legacy_open_time
        legacy_timestamp = (
            legacy_open_time.notna().mean() > 0.999 and
            legacy_open_time.median() > 1e11 and
            legacy_close_time.median() > 1e11 and
            (legacy_delta.between(86_399_000, 86_401_000)).mean() > 0.999
        )
        standard_open_time = numeric.iloc[:, 0]
        standard_close_time = numeric.iloc[:, 6]
        standard_delta = standard_close_time - standard_open_time
        standard_timestamp = (
            standard_open_time.notna().mean() > 0.999 and
            standard_open_time.median() > 1e11 and
            standard_close_time.median() > 1e11 and
            (standard_delta.between(86_399_000, 86_401_000)).mean() > 0.999
        )
        if legacy_timestamp:
            frame = pd.DataFrame({
                "open_time": numeric.iloc[:, 2],
                "close_time": numeric.iloc[:, 3],
                "quote_asset_volume": numeric.iloc[:, 6],
                "volume": numeric.iloc[:, 7],
                "number_of_trades": numeric.iloc[:, 1],
                "taker_buy_quote_asset_volume": numeric.iloc[:, 4],
                "taker_buy_base_asset_volume": numeric.iloc[:, 5],
                "low": numeric.iloc[:, 8],
                "open": numeric.iloc[:, 9],
                "close": numeric.iloc[:, 10],
                "high": numeric.iloc[:, 11],
            })
            layout = "HEADERLESS_LEGACY_UM_2020"
        elif standard_timestamp:
            frame = pd.DataFrame({
                "open_time": numeric.iloc[:, 0],
                "open": numeric.iloc[:, 1],
                "high": numeric.iloc[:, 2],
                "low": numeric.iloc[:, 3],
                "close": numeric.iloc[:, 4],
                "volume": numeric.iloc[:, 5],
                "close_time": numeric.iloc[:, 6],
                "quote_asset_volume": numeric.iloc[:, 7],
                "number_of_trades": numeric.iloc[:, 8],
                "taker_buy_base_asset_volume": numeric.iloc[:, 9],
                "taker_buy_quote_asset_volume": numeric.iloc[:, 10],
            })
            layout = "HEADERLESS_STANDARD"
        else:
            raise RuntimeError(f"D1_KLINE_TIMESTAMP_LAYOUT_INVALID: {label}")

    timestamp = pd.to_numeric(frame["open_time"], errors="coerce")
    valid = timestamp[np.isfinite(timestamp)]
    if valid.empty:
        raise RuntimeError(f"D1_KLINE_TIMESTAMP_MISSING: {label}")
    median = float(valid.median())
    unit = "us" if median >= 1e14 else "ms" if median >= 1e11 else "s" if median >= 1e8 else None
    if unit is None:
        raise RuntimeError(f"D1_KLINE_TIMESTAMP_UNIT_UNKNOWN: {label}")
    frame["date"] = pd.to_datetime(timestamp, unit=unit, utc=True).dt.floor("D")
    for column in ("open", "high", "low", "close", "volume"):
        frame[column] = pd.to_numeric(frame[column], errors="coerce")
    result = frame[["date", "open", "high", "low", "close", "volume", "quote_asset_volume"]].dropna()
    result = result.drop_duplicates("date").sort_values("date").reset_index(drop=True)
    valid_ohlc = (
        (result["low"] > 0) &
        (result["high"] >= result["low"]) &
        (result["open"] >= result["low"]) & (result["open"] <= result["high"]) &
        (result["close"] >= result["low"]) & (result["close"] <= result["high"]) &
        (result["volume"] >= 0) &
        (result["quote_asset_volume"] >= 0)
    )
    if result.empty or not bool(valid_ohlc.all()):
        raise RuntimeError(f"D1_KLINE_OHLC_OR_VOLUME_INVALID: {label}:{layout}")
    result.attrs["schema_layout"] = layout
    return result


def parse_funding_archive(payload: bytes, label: str) -> pd.DataFrame:
    frame = csv_from_zip(payload, label)
    required = {"calc_time", "funding_interval_hours", "last_funding_rate"}
    if not required.issubset(frame.columns):
        raise RuntimeError(f"D1_FUNDING_SCHEMA_INVALID: {label}:{sorted(frame.columns)}")
    timestamp = pd.to_numeric(frame["calc_time"], errors="coerce")
    valid = timestamp[np.isfinite(timestamp)]
    if valid.empty:
        raise RuntimeError(f"D1_FUNDING_TIMESTAMP_MISSING: {label}")
    median = float(valid.median())
    unit = "us" if median >= 1e14 else "ms" if median >= 1e11 else "s" if median >= 1e8 else None
    if unit is None:
        raise RuntimeError(f"D1_FUNDING_TIMESTAMP_UNIT_UNKNOWN: {label}")
    frame["time"] = pd.to_datetime(timestamp, unit=unit, utc=True)
    frame["funding_interval_hours"] = pd.to_numeric(frame["funding_interval_hours"], errors="coerce")
    frame["last_funding_rate"] = pd.to_numeric(frame["last_funding_rate"], errors="coerce")
    result = frame[["time", "funding_interval_hours", "last_funding_rate"]].dropna()
    result = result.drop_duplicates("time").sort_values("time").reset_index(drop=True)
    if result.empty or (result["funding_interval_hours"] <= 0).any():
        raise RuntimeError(f"D1_FUNDING_VALUES_INVALID: {label}")
    return result


def download_dataset(symbols: list[str], kind: str, months: list[str]) -> tuple[dict, dict]:
    first_months: dict[str, str] = {}
    with ThreadPoolExecutor(max_workers=min(MAX_WORKERS, len(symbols))) as pool:
        futures = {pool.submit(first_archive_month, symbol, kind, months): symbol for symbol in symbols}
        for future in as_completed(futures):
            symbol = futures[future]
            first_months[symbol] = future.result()

    tasks = [
        (symbol, month)
        for symbol in symbols
        for month in months
        if month >= first_months[symbol]
    ]
    parts: dict[str, list[pd.DataFrame]] = {symbol: [] for symbol in symbols}
    archive_manifest: dict[str, list[dict]] = {symbol: [] for symbol in symbols}

    def fetch_one(item: tuple[str, str]):
        symbol, month = item
        payload, checksum = fetch_verified_archive(symbol, kind, month)
        label = f"{symbol}:{month}:{kind}"
        parsed = parse_kline_archive(payload, label) if kind == "klines" else parse_funding_archive(payload, label)
        schema_layout = parsed.attrs.get("schema_layout", "FUNDING_RATE_HEADERED")
        return symbol, month, checksum, parsed, schema_layout

    with ThreadPoolExecutor(max_workers=MAX_WORKERS) as pool:
        futures = [pool.submit(fetch_one, item) for item in tasks]
        for future in as_completed(futures):
            symbol, month, checksum, parsed, schema_layout = future.result()
            parts[symbol].append(parsed)
            archive_manifest[symbol].append({
                "month": month, "sha256": checksum, "checksum_verified": True,
                "schema_layout": schema_layout,
            })

    datasets: dict[str, pd.DataFrame] = {}
    coverage: dict[str, dict] = {}
    for symbol in symbols:
        frame = pd.concat(parts[symbol], ignore_index=True)
        time_column = "date" if kind == "klines" else "time"
        frame = frame.drop_duplicates(time_column).sort_values(time_column).reset_index(drop=True)
        datasets[symbol] = frame
        coverage[symbol] = {
            "first_archive_month": first_months[symbol],
            "last_archive_month": months[-1],
            "archive_count": len(archive_manifest[symbol]),
            "row_count": int(len(frame)),
            "first_observation_utc": frame[time_column].iloc[0].isoformat(),
            "last_observation_utc": frame[time_column].iloc[-1].isoformat(),
            "all_archive_checksums_verified": all(x["checksum_verified"] for x in archive_manifest[symbol]),
            "archives": sorted(archive_manifest[symbol], key=lambda x: x["month"]),
        }
    return datasets, {"first_archive_month_by_symbol": first_months, "coverage": coverage}


def funding_window(frame: pd.DataFrame, monday: pd.Timestamp, friday: pd.Timestamp,
                   exit_time: pd.Timestamp | None = None) -> tuple[float, bool, int, str]:
    if frame is None or frame.empty:
        return 0.0, False, 0, "NO_FUNDING_HISTORY"
    week_end = friday + pd.Timedelta(days=1) - pd.Timedelta(milliseconds=1)
    # خروج درون کندل روزانه زمان دقیق ندارد؛ برای هزینه funding، تا پایان روز خروج
    # محاسبه می‌کنیم که فرضی محافظه‌کارانه است.
    close_time = min(week_end, exit_time) if exit_time is not None else week_end
    times = frame["time"].astype("int64").to_numpy()
    start_ns = monday.value
    end_ns = close_time.value
    left = int(np.searchsorted(times, start_ns, side="right"))
    right = int(np.searchsorted(times, end_ns, side="right"))
    prior_index = left - 1
    if prior_index < 0 or right <= left:
        return 0.0, False, 0, "FUNDING_WINDOW_NOT_COVERED"
    window = frame.iloc[left:right].reset_index(drop=True)
    previous = frame.iloc[prior_index]
    first_gap = (window.iloc[0]["time"] - monday).total_seconds() / 3600.0
    previous_interval = float(previous["funding_interval_hours"])
    if not np.isfinite(previous_interval) or previous_interval <= 0:
        return 0.0, False, int(len(window)), "FUNDING_INTERVAL_INVALID"
    complete = first_gap <= previous_interval * 1.5
    previous_time = previous["time"]
    previous_interval_hours = previous_interval
    for _, event in window.iterrows():
        gap_hours = (event["time"] - previous_time).total_seconds() / 3600.0
        tolerance = max(GAP_TOLERANCE_HOURS, previous_interval_hours * 0.05)
        if not np.isfinite(previous_interval_hours) or abs(gap_hours - previous_interval_hours) > tolerance:
            complete = False
            break
        previous_time = event["time"]
        previous_interval_hours = float(event["funding_interval_hours"])
    trailing_gap = (close_time - window.iloc[-1]["time"]).total_seconds() / 3600.0
    if trailing_gap > float(window.iloc[-1]["funding_interval_hours"]) * 1.5:
        complete = False
    rate_sum = float(window["last_funding_rate"].sum())
    return rate_sum, bool(complete), int(len(window)), "OK" if complete else "FUNDING_SCHEDULE_GAP"


def risk_adjusted_exit(frame: pd.DataFrame, monday: pd.Timestamp, friday: pd.Timestamp,
                       trailing_pct: float = 0.15, ma_exit_period: int = 20) -> dict:
    """خروج لانگ با تریلینگ‌استاپ ۱۵٪ از سقف قبلی یا شکست MA20 در کلوز روزانه."""
    indexed = frame.set_index("date") if "date" in frame.columns else frame
    daily = indexed.loc[monday:friday]
    if daily.empty or monday not in daily.index or friday not in daily.index:
        raise ValueError("RISK_EXIT_DAILY_WINDOW_INCOMPLETE")
    entry = float(daily.loc[monday, "open"])
    if entry <= 0:
        raise ValueError("RISK_EXIT_INVALID_ENTRY")
    close_ma = indexed["close"].rolling(ma_exit_period, min_periods=ma_exit_period).mean()
    peak = entry
    for day, candle in daily.iterrows():
        stop_level = peak * (1.0 - trailing_pct)
        day_open = float(candle["open"])
        day_low = float(candle["low"])
        day_high = float(candle["high"])
        day_close = float(candle["close"])
        # سطح توقف فقط از سقف‌های روزهای قبل محاسبه می‌شود؛ ترتیب high/low
        # داخل یک کندل روزانه نامعلوم است و از داده آینده برای ratchet استفاده نمی‌شود.
        if day_low <= stop_level:
            fill = min(day_open, stop_level)  # gap-through محافظه‌کارانه
            return {
                "return": fill / entry - 1.0, "exit_price": fill,
                "exit_date": day.date().isoformat(), "exit_time": day + pd.Timedelta(days=1) - pd.Timedelta(milliseconds=1),
                "exit_reason": "TRAILING_STOP_15PCT",
                "stop_level": stop_level, "peak_before_day": peak,
            }
        ma_value = close_ma.loc[day]
        if pd.notna(ma_value) and day_close < float(ma_value):
            return {
                "return": day_close / entry - 1.0, "exit_price": day_close,
                "exit_date": day.date().isoformat(), "exit_time": day + pd.Timedelta(days=1) - pd.Timedelta(milliseconds=1),
                "exit_reason": f"DAILY_CLOSE_BELOW_MA{ma_exit_period}",
                "stop_level": stop_level, "peak_before_day": peak,
            }
        peak = max(peak, day_high)
    last = daily.loc[friday]
    return {
        "return": float(last["close"]) / entry - 1.0, "exit_price": float(last["close"]),
        "exit_date": friday.date().isoformat(),
        "exit_time": friday + pd.Timedelta(days=1) - pd.Timedelta(milliseconds=1),
        "exit_reason": "FRIDAY_CLOSE",
        "stop_level": peak * (1.0 - trailing_pct), "peak_before_day": peak,
    }


def asset_trend_confirmed(frame: pd.DataFrame, asof: pd.Timestamp,
                          ma_period: int = 20, slope_lookback: int = 5) -> bool:
    """فیلتر ورود: کلوز بالای MA20 و شیب MA20 مثبت طی پنج روز."""
    indexed = frame.set_index("date") if "date" in frame.columns else frame
    if "sma20" not in indexed.columns:
        indexed = indexed.copy()
        indexed["sma20"] = indexed["close"].rolling(ma_period, min_periods=ma_period).mean()
        indexed["sma20_lag"] = indexed["sma20"].shift(slope_lookback)
    else:
        lag_col = f"sma20_lag_{slope_lookback}"
        if lag_col not in indexed.columns:
            indexed[lag_col] = indexed["sma20"].shift(slope_lookback)
    if asof not in indexed.index:
        return False
    row = indexed.loc[asof]
    if isinstance(row, pd.DataFrame):
        row = row.iloc[-1]
    lag_col = f"sma20_lag_{slope_lookback}" if f"sma20_lag_{slope_lookback}" in indexed.columns else "sma20_lag"
    ma_now = row.get("sma20")
    ma_then = row.get(lag_col)
    close = row.get("close")
    return bool(pd.notna(ma_now) and pd.notna(ma_then) and pd.notna(close)
                and float(close) > float(ma_now) and float(ma_now) > float(ma_then))



def market_breadth_assets(frames: dict[str, pd.DataFrame], asof: pd.Timestamp) -> list[str]:
    """دارایی‌هایی که در تاریخ تصمیم، بالاتر از MA20 بسته شده‌اند."""
    above: list[str] = []
    for symbol, frame in frames.items():
        indexed = frame.set_index("date") if "date" in frame.columns else frame
        if asof not in indexed.index:
            continue
        row = indexed.loc[asof]
        if isinstance(row, pd.DataFrame):
            row = row.iloc[-1]
        ma20 = row.get("sma20")
        close = row.get("close")
        if pd.notna(ma20) and pd.notna(close) and float(close) > float(ma20):
            above.append(symbol)
    return sorted(above)


def signal_date_for_monday(monday: pd.Timestamp) -> pd.Timestamp:
    """داده تصمیم‌گیری، جمعه کامل‌شده پیش از دوشنبه ورود است."""
    if monday.weekday() != 0:
        raise ValueError("TRADE_WEEK_START_MUST_BE_MONDAY")
    return monday - pd.Timedelta(days=3)


def decision_cutoff_for_monday(monday: pd.Timestamp) -> pd.Timestamp:
    """آخرین میلی‌ثانیه پیش از اجرای شنبه ساعت ۰۰:۰۰ UTC."""
    if monday.weekday() != 0:
        raise ValueError("TRADE_WEEK_START_MUST_BE_MONDAY")
    return monday - pd.Timedelta(days=2) - pd.Timedelta(milliseconds=1)


def trailing_funding_proxy(frame: pd.DataFrame | None, decision_cutoff: pd.Timestamp,
                           lookback_days: int = 30, holding_hours: float = 120.0) -> dict:
    """هزینه محافظه‌کارانه funding فقط از تاریخچه قابل‌مشاهده تا زمان تصمیم."""
    unavailable = {
        "complete": False, "proxy_cost": 0.0, "points": 0,
        "coverage_days": 0.0, "median_interval_hours": None,
        "p95_abs_rate_per_event": None, "expected_holding_events": None,
        "reason": "NO_TRAILING_FUNDING_HISTORY",
    }
    if frame is None or frame.empty:
        return unavailable
    start = decision_cutoff - pd.Timedelta(days=lookback_days)
    history = frame.loc[
        (frame["time"] > start) & (frame["time"] <= decision_cutoff),
        ["time", "last_funding_rate", "funding_interval_hours"],
    ].dropna().sort_values("time").reset_index(drop=True)
    if len(history) < 2:
        return unavailable
    rates = history["last_funding_rate"].astype(float).to_numpy()
    intervals = history["funding_interval_hours"].astype(float).to_numpy()
    valid = np.isfinite(rates) & np.isfinite(intervals) & (intervals > 0.0)
    history = history.loc[valid].reset_index(drop=True)
    rates = rates[valid]
    intervals = intervals[valid]
    if len(history) < 2:
        return unavailable
    median_interval = float(np.median(intervals))
    coverage_days = float(
        (history.iloc[-1]["time"] - history.iloc[0]["time"]).total_seconds() / 86400.0
    )
    expected_events = float(lookback_days * 24.0 / median_interval)
    coverage_ratio = float(len(history) / expected_events) if expected_events > 0 else 0.0
    latest_gap_hours = float(
        (decision_cutoff - history.iloc[-1]["time"]).total_seconds() / 3600.0
    )
    complete = (
        coverage_days >= float(lookback_days - 1)
        and coverage_ratio >= 0.85
        and latest_gap_hours <= median_interval * 1.5
    )
    p95_abs_rate = float(np.quantile(np.abs(rates), 0.95))
    expected_holding_events = float(holding_hours / median_interval)
    proxy_cost = float(p95_abs_rate * expected_holding_events)
    return {
        "complete": bool(complete), "proxy_cost": proxy_cost,
        "points": int(len(history)), "coverage_days": coverage_days,
        "coverage_ratio": coverage_ratio, "latest_gap_hours": latest_gap_hours,
        "median_interval_hours": median_interval,
        "p95_abs_rate_per_event": p95_abs_rate,
        "expected_holding_events": expected_holding_events,
        "reason": "OK" if complete else "TRAILING_FUNDING_HISTORY_GAP",
    }


def relative_strength_gate(asset_returns: dict[str, float], benchmark_return: float | None
                            ) -> tuple[list[str], dict[str, float]]:
    """فقط دارایی‌هایی را نگه می‌دارد که در پنجره ثابت از BTC بهتر بوده‌اند."""
    if benchmark_return is None or not np.isfinite(benchmark_return):
        return [], dict(asset_returns)
    qualified = sorted(
        symbol for symbol, value in asset_returns.items()
        if np.isfinite(value) and value > benchmark_return
    )
    rejected = {
        symbol: float(value) for symbol, value in asset_returns.items()
        if not np.isfinite(value) or value <= benchmark_return
    }
    return qualified, rejected


def weekly_panel(frames: dict[str, pd.DataFrame], btc: pd.DataFrame,
                 funding: dict[str, pd.DataFrame], cutoff: date,
                 btc_ma_period: int = 50,
                 asset_trend_filter: bool = False,
                 market_breadth_filter: bool = False,
                 breadth_min_assets: int = 5,
                 risk_exit_enabled: bool = True,
                 relative_strength_filter: bool = False,
                 relative_strength_lookback: int = 20) -> list[dict]:
    indexed = {symbol: frame.set_index("date") for symbol, frame in frames.items()}
    if asset_trend_filter or market_breadth_filter:
        for frame in indexed.values():
            frame["sma20"] = frame["close"].rolling(20, min_periods=20).mean()
            frame["sma20_lag_5"] = frame["sma20"].shift(5)
    btc_i = btc.set_index("date").copy()
    btc_i["sma_regime"] = btc_i["close"].rolling(btc_ma_period, min_periods=btc_ma_period).mean()
    earliest = min(frame["date"].min() for frame in frames.values())
    first_monday = earliest + pd.Timedelta(days=(7 - earliest.weekday()) % 7)
    last = pd.Timestamp(cutoff, tz="UTC")
    mondays = pd.date_range(first_monday, last - pd.Timedelta(days=4), freq="W-MON", tz="UTC")
    rows: list[dict] = []
    for monday in mondays:
        prior = signal_date_for_monday(monday)
        decision_cutoff = decision_cutoff_for_monday(monday)
        friday = monday + pd.Timedelta(days=4)
        eligible: list[str] = []
        features: dict[str, tuple[float, float]] = {}
        returns: dict[str, float] = {}
        above_ma20_assets = market_breadth_assets(indexed, prior) if market_breadth_filter else []
        for symbol in ASSETS:
            f = indexed[symbol]
            if prior not in f.index or monday not in f.index or friday not in f.index:
                continue
            if asset_trend_filter and not asset_trend_confirmed(f, prior):
                continue
            prior_row, monday_row, friday_row = f.loc[prior], f.loc[monday], f.loc[friday]
            if isinstance(prior_row, pd.DataFrame): prior_row = prior_row.iloc[-1]
            if isinstance(monday_row, pd.DataFrame): monday_row = monday_row.iloc[-1]
            if isinstance(friday_row, pd.DataFrame): friday_row = friday_row.iloc[-1]
            if int(prior_row["observations_since_inception"]) < WARMUP_OBSERVATIONS:
                continue
            volume_z, rsi = float(prior_row["volume_z20"]), float(prior_row["rsi14"])
            if not np.isfinite(volume_z) or not np.isfinite(rsi):
                continue
            eligible.append(symbol)
            features[symbol] = (volume_z, rsi)
            # بازده با خروج ریسک‌محور در همان هفته، نه الزاماً close جمعه.
            if risk_exit_enabled:
                returns[symbol] = risk_adjusted_exit(f, monday, friday)["return"]
            else:
                returns[symbol] = float(friday_row["close"] / monday_row["open"] - 1.0)

        btc_return_lookback = None
        btc_position = btc_i.index.get_indexer([prior])[0] if prior in btc_i.index else -1
        if btc_position >= relative_strength_lookback:
            btc_now = float(btc_i.iloc[btc_position]["close"])
            btc_then = float(btc_i.iloc[btc_position - relative_strength_lookback]["close"])
            if btc_then > 0.0:
                btc_return_lookback = btc_now / btc_then - 1.0

        relative_strength_values: dict[str, float] = {}
        relative_strength_missing: list[str] = []
        for symbol in sorted(features):
            frame = indexed[symbol]
            position = frame.index.get_indexer([prior])[0]
            if position >= relative_strength_lookback:
                then_close = float(frame.iloc[position - relative_strength_lookback]["close"])
                now_close = float(frame.iloc[position]["close"])
                if then_close > 0.0:
                    relative_strength_values[symbol] = now_close / then_close - 1.0
                else:
                    relative_strength_missing.append(symbol)
            else:
                relative_strength_missing.append(symbol)

        if relative_strength_filter:
            eligible, relative_strength_rejected = relative_strength_gate(
                relative_strength_values, btc_return_lookback
            )
            relative_strength_missing = sorted(set(relative_strength_missing) |
                                               (set(features) - set(relative_strength_values)))
        else:
            eligible = sorted(features)
            relative_strength_rejected = {}

        funding_proxy_quality: dict[str, dict] = {}
        funding_proxy_rejected: dict[str, dict] = {}
        for symbol in eligible:
            proxy = trailing_funding_proxy(funding.get(symbol), decision_cutoff)
            if proxy["complete"]:
                funding_proxy_quality[symbol] = proxy
            else:
                funding_proxy_rejected[symbol] = proxy
        relative_strength_eligible_count = len(eligible)
        eligible = [symbol for symbol in eligible if symbol in funding_proxy_quality]
        returns = {symbol: returns[symbol] for symbol in eligible}

        regime = None
        btc_close_prior = None
        btc_sma_prior = None
        if prior in btc_i.index:
            benchmark = btc_i.loc[prior]
            if isinstance(benchmark, pd.DataFrame): benchmark = benchmark.iloc[-1]
            btc_close_prior = float(benchmark["close"])
            if pd.notna(benchmark["sma_regime"]):
                btc_sma_prior = float(benchmark["sma_regime"])
                regime = bool(btc_close_prior > btc_sma_prior)

        breadth_pass = (not market_breadth_filter) or (len(above_ma20_assets) >= breadth_min_assets)
        scores: dict[str, float] = {}
        score_components: dict[str, dict] = {}
        if regime is True and breadth_pass and len(eligible) >= MIN_ELIGIBLE_ASSETS:
            volume = pd.Series({symbol: features[symbol][0] for symbol in eligible})
            rsi = pd.Series({symbol: features[symbol][1] for symbol in eligible})
            zv, zr = zscore(volume), zscore(rsi)
            if zv.notna().all() and zr.notna().all():
                composite = 0.5 * zv + 0.5 * zr
                scores = {symbol: float(composite[symbol]) for symbol in eligible}
                score_components = {
                    symbol: {
                        "volume_z20_raw": float(features[symbol][0]),
                        "rsi14_wilder_raw": float(features[symbol][1]),
                        "volume_z20_cross_sectional_z": float(zv[symbol]),
                        "rsi14_cross_sectional_z": float(zr[symbol]),
                        "asset_return_20d": relative_strength_values.get(symbol),
                        "btc_return_20d": btc_return_lookback,
                        "relative_strength_vs_btc_20d": (
                            relative_strength_values.get(symbol) - btc_return_lookback
                            if relative_strength_values.get(symbol) is not None and btc_return_lookback is not None
                            else None
                        ),
                        "score": float(composite[symbol]),
                    }
                    for symbol in eligible
                }
        ranked = sorted(scores, key=lambda symbol: (-scores[symbol], symbol))
        top2 = ranked[:TOP_N] if len(ranked) >= MIN_ELIGIBLE_ASSETS else []
        funding_actual_sums: dict[str, float] = {}
        funding_actual_complete: dict[str, bool] = {}
        funding_proxy_sums: dict[str, float] = {}
        funding_proxy_complete: dict[str, bool] = {}
        funding_cost_used: dict[str, float] = {}
        funding_proxy_details: dict[str, dict] = {}
        funding_counts: dict[str, int] = {}
        funding_reasons: dict[str, str] = {}
        if risk_exit_enabled:
            exit_details = {
                symbol: risk_adjusted_exit(indexed[symbol], monday, friday)
                for symbol in top2
            }
        else:
            exit_details = {
                symbol: {
                    "return": returns[symbol], "exit_price": float(indexed[symbol].loc[friday, "close"]),
                    "exit_date": friday.date().isoformat(),
                    "exit_time": friday + pd.Timedelta(days=1) - pd.Timedelta(milliseconds=1),
                    "exit_reason": "FRIDAY_CLOSE_NO_EARLY_EXIT",
                } for symbol in top2
            }
        for symbol in top2:
            total, actual_complete, count, reason = funding_window(
                funding.get(symbol), monday, friday, exit_details[symbol]["exit_time"]
            )
            proxy = funding_proxy_quality[symbol]
            funding_actual_sums[symbol] = total
            funding_actual_complete[symbol] = actual_complete
            funding_proxy_sums[symbol] = float(proxy["proxy_cost"])
            funding_proxy_complete[symbol] = bool(proxy["complete"])
            # کف هزینه از تاریخچه ۳۰روزه در زمان تصمیم؛ هزینه واقعی فقط می‌تواند آن را افزایش دهد.
            funding_cost_used[symbol] = max(float(total), float(proxy["proxy_cost"]))
            funding_proxy_details[symbol] = proxy
            funding_counts[symbol] = count
            funding_reasons[symbol] = reason
        rows.append({
            "monday": monday, "friday": friday, "year": int(monday.year),
            "signal_date": prior,
            "decision_cutoff_utc": decision_cutoff,
            "btc_ma_period": int(btc_ma_period),
            "btc_close_signal_date": btc_close_prior,
            "btc_sma_signal_date": btc_sma_prior,
            "eligible_assets": eligible, "scores": scores,
            "score_components": score_components,
            "relative_strength_filter": bool(relative_strength_filter),
            "relative_strength_lookback": int(relative_strength_lookback),
            "btc_return_20d": btc_return_lookback,
            "relative_strength_values": relative_strength_values,
            "relative_strength_rejected": relative_strength_rejected,
            "relative_strength_missing": relative_strength_missing,
            "relative_strength_eligible_count": relative_strength_eligible_count,
            "ranked_assets": [
                {"symbol": symbol, **score_components[symbol]}
                for symbol in ranked
            ],
            "top2": top2,
            "asset_returns": returns, "btc_bull_regime": regime,
            "above_ma20_assets": above_ma20_assets,
            "market_breadth_pass": breadth_pass,
            "asset_exit_details": exit_details,
            "funding_actual_sums": funding_actual_sums,
            "funding_actual_complete": funding_actual_complete,
            "funding_proxy_sums": funding_proxy_sums,
            "funding_proxy_complete": funding_proxy_complete,
            "funding_cost_used": funding_cost_used,
            "funding_proxy_details": funding_proxy_details,
            "funding_proxy_rejected": funding_proxy_rejected,
            "funding_event_counts": funding_counts, "funding_reasons": funding_reasons,
        })
    return rows


def extended_metrics(returns: list[float], invested_mask: list[bool] | None = None) -> dict:
    result = metrics(returns)
    values = np.asarray(returns, dtype=float)
    active = values if invested_mask is None else values[np.asarray(invested_mask, dtype=bool)]
    result["win_rate"] = round(float(np.mean(active > 0.0)), 8) if len(active) else None
    result["invested_sample_count"] = int(len(active))
    result["average_weekly_return"] = round(float(np.mean(values)), 10) if len(values) else None
    result["average_invested_week_return"] = round(float(np.mean(active)), 10) if len(active) else None
    return result


def drawdown_diagnostics(rows: list[dict]) -> dict:
    if not rows:
        return {"status": "UNAVAILABLE", "reason": "NO_WEEKLY_ROWS"}
    equity = 1.0
    peak = 1.0
    peak_friday = None
    max_dd = 0.0
    max_dd_peak_friday = None
    max_dd_peak_equity = 1.0
    max_dd_trough_friday = None
    recovery_friday = None
    worst_weeks = []
    for row in rows:
        weekly_return = float(row.get("net_return", 0.0))
        equity *= max(0.0, 1.0 + weekly_return)
        friday = row.get("friday")
        if equity >= peak:
            peak = equity
            peak_friday = friday
        drawdown = equity / peak - 1.0 if peak > 0.0 else -1.0
        if drawdown < max_dd:
            max_dd = drawdown
            max_dd_peak_friday = peak_friday
            max_dd_peak_equity = peak
            max_dd_trough_friday = friday
            recovery_friday = None
        elif max_dd_trough_friday is not None and recovery_friday is None and equity >= max_dd_peak_equity:
            recovery_friday = friday
        worst_weeks.append(row)
    worst = sorted(worst_weeks, key=lambda item: float(item.get("net_return", 0.0)))[:10]
    return {
        "status": "COMPUTED",
        "max_drawdown": round(float(max_dd), 10),
        "max_drawdown_peak_friday": str(max_dd_peak_friday) if max_dd_peak_friday is not None else None,
        "max_drawdown_trough_friday": str(max_dd_trough_friday) if max_dd_trough_friday is not None else None,
        "max_drawdown_recovery_friday": str(recovery_friday) if recovery_friday is not None else None,
        "ending_equity": round(float(equity), 10),
        "worst_weeks": [
            {
                "monday": str(item.get("monday")),
                "friday": str(item.get("friday")),
                "signal_date": str(item.get("signal_date")),
                "decision_cutoff_utc": str(item.get("decision_cutoff_utc")),
                "state": item.get("state"),
                "net_return": item.get("net_return"),
                "selected_assets": item.get("selected_assets", []),
                "selected_asset_details": item.get("selected_asset_details", []),
                "ranked_assets": item.get("ranked_assets", [])[:5],
                "btc_close_signal_date": item.get("btc_close_signal_date"),
                "btc_sma_signal_date": item.get("btc_sma_signal_date"),
                "btc_ma_period": item.get("btc_ma_period"),
            }
            for item in worst
        ],
    }


def asset_contribution_summary(rows: list[dict]) -> dict:
    totals: dict[str, dict] = {}
    for row in rows:
        for detail in row.get("selected_asset_details", []):
            symbol = detail["symbol"]
            acc = totals.setdefault(symbol, {
                "selected_weeks": 0, "positive_contribution_weeks": 0,
                "gross_contribution_sum": 0.0, "funding_cost_contribution_sum": 0.0,
                "trading_cost_contribution_sum": 0.0, "net_contribution_sum": 0.0,
            })
            acc["selected_weeks"] += 1
            acc["positive_contribution_weeks"] += int(detail["net_contribution"] > 0.0)
            acc["gross_contribution_sum"] += detail["gross_contribution"]
            acc["funding_cost_contribution_sum"] += detail["funding_cost_contribution"]
            acc["trading_cost_contribution_sum"] += detail["trading_cost_contribution"]
            acc["net_contribution_sum"] += detail["net_contribution"]
    output = {}
    for symbol, values in sorted(totals.items()):
        count = values["selected_weeks"]
        output[symbol] = {
            key: (int(value) if key in {"selected_weeks", "positive_contribution_weeks"}
                  else round(float(value), 10))
            for key, value in values.items()
        }
        output[symbol]["positive_contribution_rate"] = round(
            values["positive_contribution_weeks"] / count, 8
        ) if count else None
    return output


def regime_segmentation(rows: list[dict]) -> dict:
    buckets = {
        "BTC_ABOVE_SELECTED_MA": [],
        "BTC_AT_OR_BELOW_SELECTED_MA": [],
        "BTC_MA_UNAVAILABLE": [],
    }
    for row in rows:
        regime = row.get("btc_bull_regime")
        key = ("BTC_ABOVE_SELECTED_MA" if regime is True else
               "BTC_AT_OR_BELOW_SELECTED_MA" if regime is False else
               "BTC_MA_UNAVAILABLE")
        buckets[key].append(row)
    result = {}
    for key, group in buckets.items():
        returns = np.asarray([float(item["net_return"]) for item in group], dtype=float)
        invested = sum(item.get("state") == "INVESTED_LONG_TOP2" for item in group)
        result[key] = {
            "weeks": len(group),
            "invested_weeks": invested,
            "cash_weeks": len(group) - invested,
            "conditional_performance": {
                "compounded_return": round(float(np.prod(1.0 + returns) - 1.0), 10) if len(returns) else None,
                "mean_weekly_return": round(float(np.mean(returns)), 10) if len(returns) else None,
                "median_weekly_return": round(float(np.median(returns)), 10) if len(returns) else None,
                "weekly_volatility": round(float(np.std(returns, ddof=0)), 10) if len(returns) else None,
                "positive_week_rate": round(float(np.mean(returns > 0.0)), 8) if len(returns) else None,
                "positive_weeks": int(np.sum(returns > 0.0)),
                "negative_weeks": int(np.sum(returns < 0.0)),
                "zero_return_weeks": int(np.sum(returns == 0.0)),
            },
        }
    return result


def evaluate(panel: list[dict]) -> dict:
    by_year: dict[int, list[dict]] = {}
    all_rows: list[dict] = []
    regime_period = int(panel[0].get("btc_ma_period", 50)) if panel else 50
    cash_reasons = {
        f"BTC_AT_OR_BELOW_SMA{regime_period}": 0,
        f"BTC_SMA{regime_period}_UNAVAILABLE": 0,
        "INSUFFICIENT_ELIGIBLE_ASSETS": 0, "FEATURE_CROSS_SECTION_INVALID": 0,
        "FUNDING_HISTORY_INSUFFICIENT": 0, "INSUFFICIENT_MARKET_BREADTH": 0,
        "INSUFFICIENT_RELATIVE_STRENGTH_ASSETS": 0,
    }
    for row in panel:
        chosen = list(row["top2"])
        regime_period = int(row.get("btc_ma_period", 50))
        if row["btc_bull_regime"] is False:
            reason = f"BTC_AT_OR_BELOW_SMA{regime_period}"
        elif row["btc_bull_regime"] is None:
            reason = f"BTC_SMA{regime_period}_UNAVAILABLE"
        elif not row.get("market_breadth_pass", True):
            reason = "INSUFFICIENT_MARKET_BREADTH"
        elif len(row["eligible_assets"]) < MIN_ELIGIBLE_ASSETS:
            if row.get("relative_strength_filter") and row.get("relative_strength_eligible_count", 0) < MIN_ELIGIBLE_ASSETS:
                reason = "INSUFFICIENT_RELATIVE_STRENGTH_ASSETS"
            elif row.get("funding_proxy_rejected"):
                reason = "FUNDING_HISTORY_INSUFFICIENT"
            else:
                reason = "INSUFFICIENT_ELIGIBLE_ASSETS"
        elif not row["scores"] or len(chosen) != TOP_N:
            reason = "FEATURE_CROSS_SECTION_INVALID"
        elif not all(row["funding_proxy_complete"].get(symbol, False) for symbol in chosen):
            reason = "FUNDING_HISTORY_INSUFFICIENT"
        else:
            reason = "INVESTED_LONG_TOP2"

        if reason == "INVESTED_LONG_TOP2":
            gross = float(np.mean([row["asset_returns"][symbol] for symbol in chosen]))
            funding_cost = float(np.mean([row["funding_cost_used"][symbol] for symbol in chosen]))
            trading_cost = ROUND_TRIP_COST
            net = gross - trading_cost - funding_cost
        else:
            gross = funding_cost = trading_cost = net = 0.0
            chosen = []
            cash_reasons[reason] += 1

        selected_asset_details = []
        if reason == "INVESTED_LONG_TOP2":
            weight = 1.0 / len(chosen)
            for symbol in chosen:
                asset_gross = float(row["asset_returns"][symbol])
                asset_funding = float(row["funding_cost_used"][symbol])
                asset_actual_funding = float(row["funding_actual_sums"][symbol])
                asset_proxy_funding = float(row["funding_proxy_sums"][symbol])
                asset_actual_complete = bool(row["funding_actual_complete"][symbol])
                asset_trading = ROUND_TRIP_COST
                selected_asset_details.append({
                    "symbol": symbol, "portfolio_weight": weight,
                    "gross_return": asset_gross,
                    "funding_cost": asset_funding,
                    "funding_actual_cost": asset_actual_funding,
                    "funding_proxy_floor": asset_proxy_funding,
                    "funding_actual_complete": asset_actual_complete,
                    "funding_cost_source": "MAX_ACTUAL_AND_TRAILING_30D_P95_ABSOLUTE_PROXY",
                    "trading_cost": asset_trading,
                    "gross_contribution": weight * asset_gross,
                    "funding_cost_contribution": weight * asset_funding,
                    "trading_cost_contribution": weight * asset_trading,
                    "net_contribution": weight * (asset_gross - asset_funding - asset_trading),
                    "exit_detail": row.get("asset_exit_details", {}).get(symbol, {}),
                })
        item = {
            "monday": row["monday"], "friday": row["friday"], "year": row["year"],
            "signal_date": row.get("signal_date"),
            "decision_cutoff_utc": row.get("decision_cutoff_utc"),
            "btc_ma_period": row.get("btc_ma_period", regime_period),
            "btc_bull_regime": row.get("btc_bull_regime"),
            "btc_close_signal_date": row.get("btc_close_signal_date"),
            "btc_sma_signal_date": row.get("btc_sma_signal_date"),
            "state": reason, "selected_assets": chosen,
            "ranked_assets": row.get("ranked_assets", []),
            "score_components": row.get("score_components", {}),
            "relative_strength_filter": row.get("relative_strength_filter", False),
            "relative_strength_lookback": row.get("relative_strength_lookback", 20),
            "btc_return_20d": row.get("btc_return_20d"),
            "relative_strength_values": row.get("relative_strength_values", {}),
            "relative_strength_rejected": row.get("relative_strength_rejected", {}),
            "relative_strength_missing": row.get("relative_strength_missing", []),
            "selected_asset_details": selected_asset_details,
            "gross_return": gross, "trading_cost": trading_cost,
            "funding_cost": funding_cost, "net_return": net,
            "funding_event_counts": row["funding_event_counts"],
            "funding_reasons": row["funding_reasons"],
            "funding_cost_model": "MAX_REALIZED_AND_TRAILING_30D_P95_ABSOLUTE_PROXY",
            "market_breadth_count": len(row.get("above_ma20_assets", [])),
            "market_breadth_assets": row.get("above_ma20_assets", []),
            "exit_details": row.get("asset_exit_details", {}),
        }
        all_rows.append(item)
        by_year.setdefault(row["year"], []).append(item)

    yearly = {}
    for year, rows in sorted(by_year.items()):
        returns = [item["net_return"] for item in rows]
        invested = sum(item["state"] == "INVESTED_LONG_TOP2" for item in rows)
        yearly[str(year)] = {
            "metrics": extended_metrics(returns, [item["state"] == "INVESTED_LONG_TOP2" for item in rows]),
            "invested_weeks": invested, "cash_weeks": len(rows) - invested,
            "cash_pct": round(100.0 * (len(rows) - invested) / len(rows), 6) if rows else None,
            "funding_cost_sum": round(float(sum(item["funding_cost"] for item in rows)), 10),
            "trading_cost_sum": round(float(sum(item["trading_cost"] for item in rows)), 10),
        }

    returns = [item["net_return"] for item in all_rows]
    invested = sum(item["state"] == "INVESTED_LONG_TOP2" for item in all_rows)
    total = len(all_rows)
    return {
        "strategy": "MOMENTUM_CASH_LONG_TOP2_FRIDAY_SIGNAL_WITH_TRAILING_FUNDING_PROXY_FLOOR",
        "year_by_year": yearly,
        "entire_period": {
            "start_monday": str(all_rows[0]["monday"].date()) if all_rows else None,
            "end_friday": str(all_rows[-1]["friday"].date()) if all_rows else None,
            "metrics": extended_metrics(returns, [item["state"] == "INVESTED_LONG_TOP2" for item in all_rows]),
            "invested_weeks": invested, "cash_weeks": total - invested,
            "cash_pct": round(100.0 * (total - invested) / total, 6) if total else None,
            "cash_reason_counts": cash_reasons,
            "drawdown_diagnostics": drawdown_diagnostics(all_rows),
            "asset_contribution_summary": asset_contribution_summary(all_rows),
            "regime_segmentation": regime_segmentation(all_rows),
            "funding_cost_sum": round(float(sum(item["funding_cost"] for item in all_rows)), 10),
            "trading_cost_sum": round(float(sum(item["trading_cost"] for item in all_rows)), 10),
            "cash_time_definition": "Share of non-overlapping Monday-open-to-Friday-close weekly windows with zero exposure; includes regime, feature, eligibility and funding-data cash.",
        },
        "weekly_results": all_rows,
    }


def deflated_sharpe_ratio(returns: list[float], trial_count: int) -> dict:
    """DSR/PSR با اصلاح بیشینه شارپ مورد انتظار برای تعداد آزمون‌ها."""
    values = np.asarray(returns, dtype=float)
    values = values[np.isfinite(values)]
    trials = max(1, int(trial_count))
    if len(values) < 30:
        return {"status": "UNAVAILABLE", "value": None, "probability": None,
                "trial_count": trials, "observations": int(len(values)),
                "reason": "INSUFFICIENT_OOS_OBSERVATIONS"}
    sigma = float(np.std(values, ddof=1))
    if sigma <= 1e-15:
        return {"status": "UNAVAILABLE", "value": None, "probability": None,
                "trial_count": trials, "observations": int(len(values)),
                "reason": "ZERO_OOS_VARIANCE"}
    mean = float(np.mean(values))
    centered = values - mean
    sharpe = mean / sigma
    skew = float(np.mean(centered ** 3) / sigma ** 3)
    kurtosis = float(np.mean(centered ** 4) / sigma ** 4)
    variance = (
        1.0 - skew * sharpe + ((kurtosis - 1.0) / 4.0) * sharpe ** 2
    ) / (len(values) - 1)
    if variance <= 0.0 or not np.isfinite(variance):
        return {"status": "UNAVAILABLE", "value": None, "probability": None,
                "trial_count": trials, "observations": int(len(values)),
                "reason": "INVALID_DSR_VARIANCE"}
    standard_error = math.sqrt(variance)
    if trials == 1:
        expected_max_sharpe = 0.0
    else:
        gamma = 0.5772156649015329
        normal = NormalDist()
        expected_max_z = (
            (1.0 - gamma) * normal.inv_cdf(1.0 - 1.0 / trials)
            + gamma * normal.inv_cdf(1.0 - 1.0 / (trials * math.e))
        )
        expected_max_sharpe = standard_error * expected_max_z
    dsr_z = (sharpe - expected_max_sharpe) / standard_error
    probability = NormalDist().cdf(dsr_z)
    return {
        "status": "COMPUTED", "value": round(float(dsr_z), 8),
        "probability": round(float(probability), 8),
        "observed_weekly_sharpe": round(float(sharpe), 10),
        "expected_max_sharpe_under_null": round(float(expected_max_sharpe), 10),
        "standard_error": round(float(standard_error), 10),
        "skewness": round(float(skew), 8),
        "kurtosis_non_excess": round(float(kurtosis), 8),
        "trial_count": trials, "observations": int(len(values)),
        "method": "Deflated Sharpe Ratio: Probabilistic Sharpe Ratio adjusted by the expected maximum Sharpe across the full pre-registered research trial family.",
    }


def _sharpe_score(values: np.ndarray) -> float:
    values = np.asarray(values, dtype=float)
    if len(values) < 2:
        return float("-inf")
    sd = float(np.std(values, ddof=1))
    return float(np.mean(values) / sd * math.sqrt(WEEKS_PER_YEAR)) if sd > 1e-15 else float("-inf")


def cscv_pbo(variant_weekly_results: dict[str, list[dict]], n_blocks: int = 8) -> dict:
    """CSCV PBO: select IS-best variant, rank it on complementary OOS blocks."""
    import itertools
    names = sorted(variant_weekly_results)
    if len(names) < 2:
        return {"status": "UNAVAILABLE", "value": None, "reason": "NEED_AT_LEAST_TWO_VARIANTS"}
    by_name = {
        name: {pd.Timestamp(row["monday"]).isoformat(): float(row["net_return"])
               for row in variant_weekly_results[name]}
        for name in names
    }
    common = sorted(set.intersection(*(set(v) for v in by_name.values())))
    if len(common) < n_blocks * 4:
        return {"status": "UNAVAILABLE", "value": None, "reason": "INSUFFICIENT_COMMON_WEEKLY_OBSERVATIONS"}
    matrix = np.asarray([[by_name[name][key] for key in common] for name in names], dtype=float)
    blocks = [x for x in np.array_split(np.arange(len(common)), n_blocks) if len(x)]
    if len(blocks) != n_blocks or n_blocks % 2:
        return {"status": "UNAVAILABLE", "value": None, "reason": "INVALID_CSCV_BLOCK_LAYOUT"}
    records = []
    failures = 0
    for selected in itertools.combinations(range(n_blocks), n_blocks // 2):
        is_idx = np.concatenate([blocks[i] for i in selected])
        oos_idx = np.concatenate([blocks[i] for i in range(n_blocks) if i not in selected])
        is_scores = np.asarray([_sharpe_score(matrix[i, is_idx]) for i in range(len(names))])
        oos_scores = np.asarray([_sharpe_score(matrix[i, oos_idx]) for i in range(len(names))])
        winner = int(np.argmax(is_scores))
        chosen_oos = oos_scores[winner]
        # Rank ascending: 1=worst, N=best; average ranks for exact ties.
        less = int(np.sum(oos_scores < chosen_oos))
        equal_other = int(np.sum(oos_scores == chosen_oos)) - 1
        rank = 1.0 + less + 0.5 * equal_other
        omega = rank / (len(names) + 1.0)
        omega = min(max(omega, 1e-9), 1.0 - 1e-9)
        logit = math.log(omega / (1.0 - omega))
        is_oos_failure = logit <= 0.0
        failures += int(is_oos_failure)
        records.append({
            "is_blocks": list(selected), "is_winner": names[winner],
            "is_sharpe": float(is_scores[winner]) if np.isfinite(is_scores[winner]) else None,
            "selected_variant_oos_sharpe": float(chosen_oos) if np.isfinite(chosen_oos) else None,
            "oos_rank_ascending": rank, "oos_percentile": omega,
            "lambda": logit, "overfit_event": is_oos_failure,
        })
    return {
        "status": "COMPUTED", "value": round(failures / len(records), 8),
        "method": "Combinatorially Symmetric Cross-Validation; 8 contiguous blocks, 4 in-sample / 4 complementary out-of-sample; weekly Sharpe ranking; PBO is the fraction of IS winners at or below the OOS median rank.",
        "variant_count": len(names), "variants": names, "block_count": n_blocks,
        "split_count": len(records), "overfit_splits": failures,
        "weekly_return_matrix": [
            {"week": key, **{names[i]: float(matrix[i, j]) for i in range(len(names))}}
            for j, key in enumerate(common)
        ],
        "limitation": "Only three pre-registered BTC regime MA variants were compared; PBO is a small-family estimate and does not remove fixed-universe survivorship/selection bias.",
        "splits": records,
    }


def walk_forward(results: list[dict], trial_count: int = 15) -> dict:
    if not results:
        return {"status": "UNAVAILABLE", "reason": "NO_WEEKLY_RESULTS"}
    first = pd.Timestamp(results[0]["monday"])
    last = pd.Timestamp(results[-1]["friday"]) + pd.Timedelta(days=1)
    cursor = first + pd.DateOffset(months=6)
    cursor += pd.Timedelta(days=(7 - cursor.weekday()) % 7)
    assigned: dict[str, dict] = {}
    folds = []
    while cursor + pd.DateOffset(months=2) <= last:
        test_end = cursor + pd.DateOffset(months=2)
        fold_rows = [row for row in results if cursor <= pd.Timestamp(row["monday"]) < test_end]
        if fold_rows:
            fold_returns = [row["net_return"] for row in fold_rows]
            fold_invested = [row["state"] == "INVESTED_LONG_TOP2" for row in fold_rows]
            folds.append({
                "train_start": (cursor - pd.DateOffset(months=6)).date().isoformat(),
                "train_end": (cursor - pd.Timedelta(days=1)).date().isoformat(),
                "test_start": cursor.date().isoformat(),
                "test_end_exclusive": test_end.date().isoformat(),
                "metrics": extended_metrics(fold_returns, fold_invested),
            })
            for row in fold_rows:
                assigned.setdefault(pd.Timestamp(row["monday"]).isoformat(), row)
        cursor += pd.DateOffset(months=1)
        cursor += pd.Timedelta(days=(7 - cursor.weekday()) % 7)
    oos_rows = sorted(assigned.values(), key=lambda row: row["monday"])
    oos_returns = [row["net_return"] for row in oos_rows]
    oos_invested = [row["state"] == "INVESTED_LONG_TOP2" for row in oos_rows]
    oos_metrics = extended_metrics(oos_returns, oos_invested)
    dsr = deflated_sharpe_ratio(oos_returns, trial_count)
    pbo = {"status": "UNAVAILABLE", "value": None,
           "reason": "PBO is supplied from the complete pre-registered research family by the caller."}
    brier = {"status": "NOT_APPLICABLE", "value": None,
             "reason": "The strategy emits no probability forecast."}
    return {
        "status": "COMPUTED" if oos_rows else "UNAVAILABLE",
        "method": "Rolling 6-month history / 2-month test / 1-month step; fixed rules, no parameter fitting. Overlapping test windows are deduplicated by first test-fold assignment.",
        "train_months": 6, "test_months": 2, "step_months": 1,
        "fold_count": len(folds),
        "oos_start": str(oos_rows[0]["monday"].date()) if oos_rows else None,
        "oos_end": str(oos_rows[-1]["friday"].date()) if oos_rows else None,
        "oos_week_count": len(oos_rows),
        "oos_metrics": oos_metrics,
        "oos_drawdown_diagnostics": drawdown_diagnostics(oos_rows),
        "oos_asset_contribution_summary": asset_contribution_summary(oos_rows),
        "oos_regime_segmentation": regime_segmentation(oos_rows),
        "dsr_z": dsr,
        "pbo": pbo, "brier_score": brier, "folds": folds,
    }


def gate_result(wf: dict) -> dict:
    metrics_oos = wf.get("oos_metrics", {})
    dd = metrics_oos.get("max_drawdown")
    pf = metrics_oos.get("profit_factor")
    sharpe = metrics_oos.get("sharpe_ratio")
    win = metrics_oos.get("win_rate")
    dsr = wf.get("dsr_z", {}).get("value")
    pbo = wf.get("pbo", {}).get("value")
    checks = {
        "OOS_WIN_RATE_GT_50_PERCENT": win is not None and win > 0.50,
        "OOS_PROFIT_FACTOR_GT_1_50": pf is not None and pf > 1.50,
        "OOS_SHARPE_GE_1_20": sharpe is not None and sharpe >= 1.20,
        "OOS_MAX_DD_LT_30_PERCENT": dd is not None and dd > -0.30,
        "PBO_LT_0_40": pbo is not None and pbo < 0.40,
        "DSR_Z_GT_1_00": dsr is not None and dsr > 1.00,
    }
    return {"gate": "COMBINED_RESEARCH_ACCEPTANCE", "status": "PASS" if all(checks.values()) else "FAIL",
            "checks": checks, "failed_checks": [key for key, passed in checks.items() if not passed]}


def owner_acceptance_gate(wf: dict) -> dict:
    """آستانه مالک به‌علاوه الزامات آماری سند مادر."""
    metrics_oos = wf.get("oos_metrics", {})
    dd = metrics_oos.get("max_drawdown")
    pf = metrics_oos.get("profit_factor")
    sharpe = metrics_oos.get("sharpe_ratio")
    win = metrics_oos.get("win_rate")
    dsr = wf.get("dsr_z", {}).get("value")
    pbo = wf.get("pbo", {}).get("value")
    checks = {
        "OOS_MAX_DRAWDOWN_LT_30_PERCENT": dd is not None and dd > -0.30,
        "OOS_PROFIT_FACTOR_GT_1_50": pf is not None and pf > 1.50,
        "CSCV_PBO_LT_0_40": pbo is not None and pbo < 0.40,
        "OOS_WIN_RATE_GT_50_PERCENT": win is not None and win > 0.50,
        "OOS_SHARPE_GE_1_20": sharpe is not None and sharpe >= 1.20,
        "DSR_Z_GT_1_00": dsr is not None and dsr > 1.00,
    }
    return {
        "gate": "OWNER_PRODUCTION_ACCEPTANCE",
        "status": "PASS" if all(checks.values()) else "FAIL",
        "checks": checks,
        "failed_checks": [name for name, passed in checks.items() if not passed],
    }


def ma_variant_oos_comparison(variants: dict[str, dict], pbo: dict, trial_count: int = 15) -> dict:
    """برای هر MA، OOS مستقل محاسبه می‌شود؛ انتخاب بر مبنای کل نمونه ممنوع است."""
    comparison: dict[str, dict] = {}
    for period in (40, 50, 60):
        item = variants[str(period)]
        wf = walk_forward(item["weekly_results"], trial_count=trial_count)
        wf["pbo"] = pbo
        comparison[f"BTC_MA{period}"] = {
            "entire_period": {
                key: value for key, value in item["entire_period"].items()
                if key != "weekly_results"
            },
            "walk_forward": wf,
            "legacy_research_gate": gate_result(wf),
            "owner_acceptance_gate": owner_acceptance_gate(wf),
            "year_by_year": item.get("year_by_year", {}),
        }
    return comparison


def main() -> None:
    now = datetime.now(timezone.utc).date()
    last_complete_month_end = date(now.year, now.month, 1) - timedelta(days=1)
    months = month_range(SCAN_START, month_of(last_complete_month_end))
    kline_symbols = [BTC, *ASSETS]
    funding_symbols = list(ASSETS)

    klines, kline_manifest = download_dataset(kline_symbols, "klines", months)
    funding, funding_manifest = download_dataset(funding_symbols, "funding_rate", months)

    cutoff = min(frame["date"].max().date() for frame in klines.values())
    raw_assets = {symbol: frame[frame["date"].dt.date <= cutoff].copy() for symbol, frame in klines.items()}
    # Volume_Z20 uses base-asset futures volume consistently across venues:
    # OKX volCcy, Bybit volume, Binance USD-M volume.
    frames = {symbol: add_features(raw_assets[symbol]) for symbol in ASSETS}
    btc = add_features(raw_assets[BTC])
    variants_v1: dict[str, dict] = {}
    variants_v2: dict[str, dict] = {}
    diag_risk_exit: dict[str, dict] = {}
    diag_ma20_trend: dict[str, dict] = {}
    diag_market_breadth: dict[str, dict] = {}

    for ma_period in (40, 50, 60):
        panel_v1 = weekly_panel(
            frames, btc, funding, cutoff, btc_ma_period=ma_period,
            asset_trend_filter=False, market_breadth_filter=False,
            risk_exit_enabled=False, relative_strength_filter=False,
        )
        panel_v2 = weekly_panel(
            frames, btc, funding, cutoff, btc_ma_period=ma_period,
            asset_trend_filter=False, market_breadth_filter=False,
            risk_exit_enabled=False, relative_strength_filter=True,
            relative_strength_lookback=20,
        )
        panel_diag_risk = weekly_panel(
            frames, btc, funding, cutoff, btc_ma_period=ma_period,
            asset_trend_filter=False, market_breadth_filter=False,
            risk_exit_enabled=True, relative_strength_filter=False,
        )
        panel_diag_trend = weekly_panel(
            frames, btc, funding, cutoff, btc_ma_period=ma_period,
            asset_trend_filter=True, market_breadth_filter=False,
            risk_exit_enabled=False, relative_strength_filter=False,
        )
        panel_diag_breadth = weekly_panel(
            frames, btc, funding, cutoff, btc_ma_period=ma_period,
            asset_trend_filter=False, market_breadth_filter=True,
            breadth_min_assets=5, risk_exit_enabled=False,
            relative_strength_filter=False,
        )
        key = str(ma_period)
        variants_v1[key] = evaluate(panel_v1)
        variants_v2[key] = evaluate(panel_v2)
        diag_risk_exit[key] = evaluate(panel_diag_risk)
        diag_ma20_trend[key] = evaluate(panel_diag_trend)
        diag_market_breadth[key] = evaluate(panel_diag_breadth)

    family_variants = {}
    for period in (40, 50, 60):
        key = str(period)
        family_variants[f"V1_OWNER_FORMULA_BTC_MA{period}"] = variants_v1[key]["weekly_results"]
        family_variants[f"V2_RELATIVE_STRENGTH_BTC_MA{period}"] = variants_v2[key]["weekly_results"]
        family_variants[f"DIAG_RISK_EXIT_BTC_MA{period}"] = diag_risk_exit[key]["weekly_results"]
        family_variants[f"DIAG_MA20_TREND_BTC_MA{period}"] = diag_ma20_trend[key]["weekly_results"]
        family_variants[f"DIAG_MARKET_BREADTH_BTC_MA{period}"] = diag_market_breadth[key]["weekly_results"]

    research_trial_count = len(family_variants)
    pbo_family = cscv_pbo(family_variants)

    result_v1 = variants_v1["50"]
    wf_v1 = walk_forward(result_v1["weekly_results"], trial_count=research_trial_count)
    wf_v1["pbo"] = pbo_family
    gate_v1 = gate_result(wf_v1)
    owner_gate_v1 = owner_acceptance_gate(wf_v1)

    result_v2 = variants_v2["50"]
    wf_v2 = walk_forward(result_v2["weekly_results"], trial_count=research_trial_count)
    wf_v2["pbo"] = pbo_family
    gate_v2 = gate_result(wf_v2)
    owner_gate_v2 = owner_acceptance_gate(wf_v2)

    ma_oos_v1 = ma_variant_oos_comparison(variants_v1, pbo_family, research_trial_count)
    ma_oos_v2 = ma_variant_oos_comparison(variants_v2, pbo_family, research_trial_count)
    ma_diag_risk_exit = ma_variant_oos_comparison(diag_risk_exit, pbo_family, research_trial_count)
    ma_diag_ma20_trend = ma_variant_oos_comparison(diag_ma20_trend, pbo_family, research_trial_count)
    ma_diag_market_breadth = ma_variant_oos_comparison(diag_market_breadth, pbo_family, research_trial_count)

    if owner_gate_v1["status"] == "PASS":
        active_version = "V1_OWNER_FORMULA_CROSS_SECTIONAL_TOP2"
        candidate_version = active_version
    elif owner_gate_v2["status"] == "PASS":
        active_version = "V2_RELATIVE_STRENGTH_20D_VS_BTC"
        candidate_version = active_version
    else:
        active_version = "NONE"
        candidate_version = "V2_RELATIVE_STRENGTH_20D_VS_BTC"

    if candidate_version == "V1_OWNER_FORMULA_CROSS_SECTIONAL_TOP2":
        result, wf, gate, owner_gate = result_v1, wf_v1, gate_v1, owner_gate_v1
        candidate_ma_oos = ma_oos_v1
    else:
        result, wf, gate, owner_gate = result_v2, wf_v2, gate_v2, owner_gate_v2
        candidate_ma_oos = ma_oos_v2

    funding_coverage = {
        symbol: {
            **funding_manifest["coverage"][symbol],
            "funding_interval_hours_seen": sorted(
                float(x) for x in funding[symbol]["funding_interval_hours"].dropna().unique()
            ),
        }
        for symbol in funding_symbols
    }
    output = {
        "schema_version": "1.0.0",
        "research_status": "EXPLORATORY_NOT_APPROVED_FOR_TRADING",
        "production_status": "NOT_ELIGIBLE",
        "data": {
            "provider": "Binance Vision",
            "market": "USD_M_PERPETUAL",
            "interval": "1d",
            "data_cutoff_utc": str(cutoff),
            "benchmark_only": BTC,
            "fixed_tradable_assets": list(ASSETS),
            "kline_first_archive_month_by_symbol": kline_manifest["first_archive_month_by_symbol"],
            "funding_first_archive_month_by_symbol": funding_manifest["first_archive_month_by_symbol"],
            "kline_coverage": kline_manifest["coverage"],
            "funding_coverage": funding_coverage,
            "archive_integrity": "SHA256_CHECKSUM_VERIFIED_FOR_EVERY_DOWNLOADED_MONTHLY_ARCHIVE",
            "archive_license": "CC BY-NC-SA 4.0; personal non-production research use only, subject to applicable Binance terms.",
            "production_use": "NOT_ELIGIBLE",
            "iran_eligibility": "NEEDS_REVIEW_UNDER_SUPPLEMENTAL_TERMS; NOT_USED_FOR_LIVE_DELIVERY",
            "data_limitations": [
                "Single-exchange historical dataset; not a multi-venue execution model.",
                "Fixed current eight-asset universe retains survivorship and selection bias.",
                "Binance Vision data is used only for non-production historical research; it is not eligible as a live production feed.",
                "Iran-specific eligibility under the supplemental Binance Terms of Use remains unverified; no production signal delivery is based on this archive.",
                "Order-book impact, liquidation, basis and exchange outages are not modeled.",
                "Funding history eligibility is checked only on the trailing 30 days available at the Friday decision cutoff; future funding completeness never gates entry.",
            ],
        },
        "methodology": {
            "regime": "Three pre-registered BTC close regime variants: SMA40, SMA50, SMA60; bullish only when the completed prior-Friday close is above the selected SMA; otherwise 100% cash.",
            "v2_relative_strength": "V2 eligibility gate: at the completed prior-Friday close, an asset must have outperformed BTC over the prior 20 daily observations. The unchanged owner score ranks only the qualified assets; fewer than four qualified assets means CASH. No threshold is fitted.",
            "legacy_ma20_trend_diagnostic": "A prior experiment required an alt close above its MA20 with a rising MA20. It is retained only as an isolated diagnostic, not as V2.",
            "legacy_market_breadth_diagnostic": "A prior experiment required at least 5 of 8 alts above MA20. It is retained only as an isolated diagnostic, not as V3.",
            "risk_exit_diagnostic": "A 15% trailing stop and daily close below MA20 overlay was tested separately. It is not part of V1 or V2 because it materially changed the holding mechanism and is retained only as a diagnostic.",
            "risk_exit_cost_timing": "For the diagnostic exit overlay, funding is counted through the daily exit bar close; daily OHLCV cannot identify the intraday stop timestamp, so same-day funding treatment is conservative.",

            "ranking": "0.5 * cross_section_z(Volume_Z20) + 0.5 * cross_section_z(RSI_14)",
            "features": "Volume_Z20 uses base-asset volume from Binance USD-M Futures daily klines; Wilder RSI14 uses daily USD-M futures closes. Both features are cross-sectionally z-scored within the eligible universe and use data through the completed prior Friday candle only.",
            "cross_section": "Fixed eight tradable assets; minimum four eligible symbols; deterministic score-descending then symbol-ascending tie-break.",
            "execution": "Decision Saturday 00:00 UTC using the completed prior-Friday candle; enter the following Monday open; V1 and V2 hold through Friday close; non-overlapping weekly windows. The risk-exit overlay is a separate diagnostic only.",
            "portfolio": "Bull regime: 100% long top two, equal 50/50, 1x notional. Bear regime: 100% cash. No shorts.",
            "costs": {
                "fee_per_side": 0.0004, "slippage_per_side": 0.0002,
                "round_trip_trading_cost": ROUND_TRIP_COST,
                "funding": "Conservative floor: maximum of realized funding-event sum during the holding window and a trailing-30-day 95th-percentile absolute funding-rate proxy computed at decision time.",
                "application": "Round-trip fee and slippage charged on invested weeks; funding cost floor is applied per selected asset and averaged across equal-weight positions. Future funding availability is not an entry condition.",
            },
            "funding_window": "Realized funding events strictly after Monday 00:00 UTC and through Friday 23:59:59.999 UTC are used only for PnL cost measurement. A separate trailing 30-day history-quality gate and P95 absolute-rate cost floor use only information available by Saturday 00:00 UTC.",
            "walk_forward": "6-month rolling history / 2-month test / 1-month step; fixed rules are not fitted. Overlapping OOS weeks are counted once in the combined OOS series.",
            "universe_bias": "The eight assets were fixed from prior research and are not a point-in-time universe. Results retain survivorship and selection bias.",
            "anti_recycling_assessment": {
                "prior_rejected_family": "VTM — Volume-Triggered Momentum",
                "distinction": "The owner-directed model is a weekly cross-sectional ranker with a BTC regime filter and a fixed top-two portfolio; it does not use a single-asset volume-spike trigger. It still reuses Volume_Z20 and RSI14, so it is treated as a research challenger rather than a proven novel strategy.",
                "status": "OWNER_DIRECTED_RESEARCH_CHALLENGER_REQUIRES_INDEPENDENT_VALIDATION"
            },
            "lookahead_audit": {
                "decision_schedule_utc": "Saturday 00:00",
                "signal_candle": "Completed prior Friday daily candle",
                "signal_date_rule": "Trade Monday minus 3 calendar days",
                "decision_cutoff_utc_rule": "Trade Monday minus 2 days minus 1 millisecond",
                "entry": "Following Monday open",
                "features_use_only_data_at_or_before_signal_candle": True,
                "funding_history_quality_uses_only_data_at_or_before_decision_cutoff": True,
                "future_funding_events_used_only_for_realized_cost_measurement": True,
                "future_funding_completeness_never_gates_entry": True
            },
        },
        "strategy": {
            "primary_version": candidate_version,
            "active_version": active_version,
            "primary_variant": "BTC_MA50",
            "candidate_gate_status": owner_gate["status"],
            "v1_status": owner_gate_v1["status"],
            "v2_status": owner_gate_v2["status"],
            "v3_status": "NOT_BUILT_WAITING_FOR_V2_RESULT",
            "confidence": "NOT_CALIBRATED",
            "expected_value": "NOT_CALIBRATED",
            "hypothesis": (
                "In BTC close > MA50 regimes, the two highest-scoring eligible altcoin futures "
                "contracts, ranked by 0.5*cross_sectional_z(Volume_Z20) + "
                "0.5*cross_sectional_z(Wilder_RSI14), outperform a cash benchmark over the "
                "following Monday-to-Friday holding window."
            ),
            "falsification": (
                "Reject the candidate if OOS MaxDD is not <30%, OOS Profit Factor is not >1.5, "
                "CSCV PBO is not <0.40, OOS win rate is not >50%, OOS Sharpe is <1.2, "
                "or multi-trial DSR Z is <=1.0."
            ),
            "entry_confirmation": {
                "minimum_eligible_assets": MIN_ELIGIBLE_ASSETS,
                "maximum_positions": TOP_N,
                "asset_trend_filter": False,
                "market_breadth_filter": False,
                "relative_strength_filter": candidate_version == "V2_RELATIVE_STRENGTH_20D_VS_BTC",
                "relative_strength_lookback": 20,
            },
            "funding_cost_model": "MAX_REALIZED_FUNDING_AND_TRAILING_30D_P95_ABSOLUTE_RATE_PROXY",
            "entire_period": {k: v for k, v in result["entire_period"].items() if k != "weekly_results"},
            "year_by_year": result["year_by_year"],
            "walk_forward": wf,
            "acceptance_gate": gate,
            "owner_acceptance_gate": owner_gate,
            "owner_targets": {
                "oos": {
                    "max_drawdown_below_30_percent": wf["oos_metrics"]["max_drawdown"] is not None and wf["oos_metrics"]["max_drawdown"] > -0.30,
                    "profit_factor_above_1_50": wf["oos_metrics"]["profit_factor"] is not None and wf["oos_metrics"]["profit_factor"] > 1.50,
                    "pbo_below_0_40": pbo_family.get("value") is not None and pbo_family["value"] < 0.40,
                    "win_rate_above_50_percent": wf["oos_metrics"]["win_rate"] is not None and wf["oos_metrics"]["win_rate"] > 0.50,
                    "sharpe_at_least_1_20": wf["oos_metrics"]["sharpe_ratio"] is not None and wf["oos_metrics"]["sharpe_ratio"] >= 1.20,
                    "dsr_z_above_1_00": wf["dsr_z"].get("value") is not None and wf["dsr_z"]["value"] > 1.00,
                }
            },
            "research_trial_count": research_trial_count,
            "research_trial_family": sorted(family_variants),
            "pbo_family": pbo_family,
            "v1_baseline": {
                "version": "V1_OWNER_FORMULA_CROSS_SECTIONAL_TOP2",
                "hypothesis": "Cross-sectional relative leadership from volume surprise plus RSI momentum in BTC MA50 bullish regimes.",
                "entire_period": {k: v for k, v in result_v1["entire_period"].items() if k != "weekly_results"},
                "walk_forward": wf_v1,
                "acceptance_gate": gate_v1,
                "owner_acceptance_gate": owner_gate_v1,
                "pbo": pbo_family,
                "ma_variant_oos_comparison": ma_oos_v1,
            },
            "v2_baseline": {
                "version": "V2_RELATIVE_STRENGTH_20D_VS_BTC",
                "hypothesis": "In BTC MA50 bullish regimes, only alts outperforming BTC over the previous 20 daily observations remain eligible; the unchanged owner score selects the top two.",
                "falsification": "The same six OOS acceptance checks used for V1; no threshold tuning.",
                "entire_period": {k: v for k, v in result_v2["entire_period"].items() if k != "weekly_results"},
                "walk_forward": wf_v2,
                "acceptance_gate": gate_v2,
                "owner_acceptance_gate": owner_gate_v2,
                "pbo": pbo_family,
                "ma_variant_oos_comparison": ma_oos_v2,
            },
            "legacy_diagnostics": {
                "risk_exit_overlay": {
                    "status": "DIAGNOSTIC_ONLY",
                    "ma_variant_oos_comparison": ma_diag_risk_exit,
                },
                "asset_ma20_trend_filter": {
                    "status": "DIAGNOSTIC_ONLY",
                    "ma_variant_oos_comparison": ma_diag_ma20_trend,
                },
                "market_breadth_filter": {
                    "status": "DIAGNOSTIC_ONLY",
                    "ma_variant_oos_comparison": ma_diag_market_breadth,
                },
            },
            "version_history": [
                {"version": "V1_OWNER_FORMULA_CROSS_SECTIONAL_TOP2", "status": owner_gate_v1["status"], "failed_checks": owner_gate_v1["failed_checks"]},
                {"version": "V2_RELATIVE_STRENGTH_20D_VS_BTC", "status": owner_gate_v2["status"], "failed_checks": owner_gate_v2["failed_checks"]},
                {"version": "V3", "status": "NOT_BUILT", "reason": "V3 is permitted only after the actual V2 result is FAIL."},
            ],
            "variant_comparison": candidate_ma_oos,
            "ma_variant_oos_comparison": candidate_ma_oos,
            "v1_variant_comparison": ma_oos_v1,
            "v2_variant_comparison": ma_oos_v2,
            "v3_variant_comparison": {
                "status": "NOT_BUILT",
                "reason": "V3 is not built before a verified V2 FAIL.",
            },
        },
    }
    Path("artifacts").mkdir(exist_ok=True)
    Path("artifacts/momentum_cash_futures_results.json").write_text(
        json.dumps(output, ensure_ascii=False, indent=2, allow_nan=False, default=json_default) + "\n",
        encoding="utf-8",
    )
    print(json.dumps({
        "research_status": output["research_status"],
        "data_cutoff_utc": output["data"]["data_cutoff_utc"],
        "oos": wf.get("oos_metrics"),
        "gate": gate,
    }, ensure_ascii=False, indent=2, allow_nan=False, default=json_default))


if __name__ == "__main__":
    main()
