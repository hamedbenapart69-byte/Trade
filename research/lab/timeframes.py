"""Closed-bar resampling and Ichimoku context for RESEARCH_ONLY timeframe shifts."""
from __future__ import annotations

import numpy as np
import pandas as pd

from .signals import ichimoku

HOUR_MS = 3_600_000


def resample_complete_bars(
    frames: dict[str, pd.DataFrame],
    source_interval_hours: int,
    target_interval_hours: int,
) -> dict[str, pd.DataFrame]:
    if source_interval_hours <= 0 or target_interval_hours <= source_interval_hours:
        raise ValueError("target_timeframe_must_be_larger_than_source")
    if target_interval_hours % source_interval_hours:
        raise ValueError("target_timeframe_must_be_integer_multiple_of_source")
    expected = target_interval_hours // source_interval_hours
    rule = f"{target_interval_hours}h"
    output = {}
    for symbol, raw in frames.items():
        d = raw.sort_values("timestamp_ms").copy()
        index = pd.to_datetime(d.timestamp_ms, unit="ms", utc=True)
        d.index = index
        grouped = d.resample(rule, origin="epoch", label="left", closed="left")
        bars = grouped.agg({
            "open": "first",
            "high": "max",
            "low": "min",
            "close": "last",
            "volume_quote_usdt": "sum",
        })
        counts = grouped.size()
        bars = bars[counts == expected].dropna(subset=["open", "high", "low", "close"])
        bars["timestamp_ms"] = bars.index.astype("int64") // 1_000_000
        bars["instrument_id"] = symbol
        result = bars.reset_index(drop=True)[
            ["timestamp_ms", "open", "high", "low", "close", "volume_quote_usdt", "instrument_id"]
        ]
        output[symbol] = result
    return output


def add_timeframe_context(
    frames: dict[str, pd.DataFrame],
    base_interval_hours: int,
    higher_interval_hours: int,
    constants: dict | None = None,
) -> dict[str, pd.DataFrame]:
    constants = constants or {"tenkan": 9, "kijun": 26, "senkou_b": 52, "atr_period": 14}
    if higher_interval_hours <= base_interval_hours or higher_interval_hours % base_interval_hours:
        raise ValueError("invalid_higher_timeframe")
    higher_frames = resample_complete_bars(
        frames, base_interval_hours, higher_interval_hours
    )
    output = {}
    for symbol, raw in frames.items():
        base = ichimoku(
            raw,
            tenkan=int(constants["tenkan"]),
            kijun=int(constants["kijun"]),
            senkou_b=int(constants["senkou_b"]),
        ).sort_values("timestamp_ms").reset_index(drop=True)
        base_close_times = pd.to_datetime(
            base.timestamp_ms + base_interval_hours * HOUR_MS, unit="ms", utc=True
        )
        higher = ichimoku(
            higher_frames[symbol],
            tenkan=int(constants["tenkan"]),
            kijun=int(constants["kijun"]),
            senkou_b=int(constants["senkou_b"]),
        ).sort_values("timestamp_ms").reset_index(drop=True)
        higher_close_times = pd.to_datetime(
            higher.timestamp_ms + higher_interval_hours * HOUR_MS,
            unit="ms",
            utc=True,
        )
        higher = higher.set_index(higher_close_times)
        base = base.set_index(base_close_times)

        # The higher-timeframe state becomes available only at its actual close.
        base["higher_bull"] = (
            higher.ichi_bull_state.reindex(base.index, method="ffill")
            .astype("boolean").fillna(False).astype(bool)
        )
        base["higher_bear"] = (
            higher.ichi_bear_state.reindex(base.index, method="ffill")
            .astype("boolean").fillna(False).astype(bool)
        )
        base["ichimoku_mtf_state"] = np.select(
            [
                base.ichi_bull_state & base.higher_bull,
                base.ichi_bear_state & base.higher_bear,
            ],
            [1, -1],
            default=0,
        )

        previous_close = base.close.shift(1)
        true_range = pd.concat(
            [
                base.high - base.low,
                (base.high - previous_close).abs(),
                (base.low - previous_close).abs(),
            ],
            axis=1,
        ).max(axis=1)
        atr_period = int(constants["atr_period"])
        base["atr14"] = true_range.rolling(atr_period, min_periods=atr_period).mean()
        base["ema50"] = base.close.ewm(span=50, adjust=False, min_periods=50).mean()
        base["ema200"] = base.close.ewm(span=200, adjust=False, min_periods=200).mean()
        base["buy_hold_signal"] = 1
        base["timeframe_interval_hours"] = base_interval_hours
        output[symbol] = base.reset_index(drop=True)
    return output
