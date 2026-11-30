"""Deterministic Ichimoku, multi-timeframe, relative-strength and volume features."""
from __future__ import annotations

import numpy as np
import pandas as pd


def ichimoku(frame: pd.DataFrame, tenkan: int = 9, kijun: int = 26, senkou_b: int = 52) -> pd.DataFrame:
    d = frame.copy()
    sort_key = "timestamp_ms" if "timestamp_ms" in d.columns else "time"
    d = d.sort_values(sort_key)
    midpoint = lambda n: (
        d.high.rolling(n, min_periods=n).max()
        + d.low.rolling(n, min_periods=n).min()
    ) / 2.0
    d["tenkan"] = midpoint(tenkan)
    d["kijun"] = midpoint(kijun)
    d["senkou_a_visible"] = ((d["tenkan"] + d["kijun"]) / 2.0).shift(kijun)
    d["senkou_b_visible"] = midpoint(senkou_b).shift(kijun)
    d["cloud_top"] = d[["senkou_a_visible", "senkou_b_visible"]].max(axis=1)
    d["cloud_bottom"] = d[["senkou_a_visible", "senkou_b_visible"]].min(axis=1)

    # Trend state is persistent; breakout events remain separate features.
    d["ichi_bull_state"] = (d.close > d.cloud_top) & (d.tenkan > d.kijun)
    d["ichi_bear_state"] = (d.close < d.cloud_bottom) & (d.tenkan < d.kijun)
    d["ichi_long"] = d["ichi_bull_state"] & (d.close.shift(1) <= d.cloud_top.shift(1))
    d["ichi_short"] = d["ichi_bear_state"] & (d.close.shift(1) >= d.cloud_bottom.shift(1))
    return d


def add_context(
    frames: dict[str, pd.DataFrame],
    parameters: dict | None = None,
    constants: dict | None = None,
) -> dict[str, pd.DataFrame]:
    parameters = parameters or {
        "rs_lookback_bars": 168,
        "volume_lookback": 20,
        "volume_ratio_min": 1.2,
    }
    constants = constants or {
        "tenkan": 9,
        "kijun": 26,
        "senkou_b": 52,
        "atr_period": 14,
    }
    out: dict[str, pd.DataFrame] = {}
    hourly_rs: dict[str, pd.Series] = {}

    for symbol, raw in frames.items():
        d = ichimoku(
            raw,
            tenkan=int(constants["tenkan"]),
            kijun=int(constants["kijun"]),
            senkou_b=int(constants["senkou_b"]),
        )
        # OKX timestamps are candle OPEN; decisions are timestamped at candle CLOSE.
        close_index = pd.to_datetime(d.timestamp_ms + 3_600_000, unit="ms", utc=True)
        d = d.set_index(close_index)
        d["ema50"] = d.close.ewm(span=50, adjust=False, min_periods=50).mean()
        d["ema200"] = d.close.ewm(span=200, adjust=False, min_periods=200).mean()
        d["realized_vol_24"] = d.close.pct_change().rolling(24, min_periods=24).std(ddof=0)
        previous_close = d.close.shift(1)
        true_range = pd.concat(
            [(d.high - d.low), (d.high - previous_close).abs(), (d.low - previous_close).abs()],
            axis=1,
        ).max(axis=1)
        atr_period = int(constants["atr_period"])
        volume_lookback = int(parameters["volume_lookback"])
        rs_lookback = int(parameters["rs_lookback_bars"])
        d["atr14"] = true_range.rolling(atr_period, min_periods=atr_period).mean()
        d["volume_sma20"] = d.volume_quote_usdt.rolling(
            volume_lookback, min_periods=volume_lookback
        ).mean()
        d["volume_ratio20"] = d.volume_quote_usdt / d.volume_sma20.replace(0, np.nan)
        d["rs_7d"] = d.close / d.close.shift(rs_lookback) - 1.0

        h4 = d[["open", "high", "low", "close", "volume_quote_usdt"]].resample(
            "4h", label="right", closed="right"
        ).agg({
            "open": "first", "high": "max", "low": "min",
            "close": "last", "volume_quote_usdt": "sum",
        }).dropna()
        h4 = ichimoku(h4.reset_index(names="time")).set_index("time")
        d1 = d[["open", "high", "low", "close", "volume_quote_usdt"]].resample(
            "1D", label="right", closed="right"
        ).agg({
            "open": "first", "high": "max", "low": "min",
            "close": "last", "volume_quote_usdt": "sum",
        }).dropna()
        d1 = ichimoku(d1.reset_index(names="time")).set_index("time")

        # Forward-fill only after the higher-timeframe candle's actual close.
        h4_available_at = h4.index.to_series().reindex(d.index, method="ffill")
        d["mtf_4h_context_close_time"] = h4_available_at.to_numpy()
        d["mtf_1d_context_close_time"] = d1.index.to_series().reindex(
            d.index, method="ffill"
        ).to_numpy()
        d["mtf_4h_bull"] = (
            h4.ichi_bull_state.reindex(d.index, method="ffill")
            .astype("boolean").fillna(False).astype(bool)
        )
        d["mtf_4h_bear"] = (
            h4.ichi_bear_state.reindex(d.index, method="ffill")
            .astype("boolean").fillna(False).astype(bool)
        )
        d["mtf_1d_bull"] = (
            d1.ichi_bull_state.reindex(d.index, method="ffill")
            .astype("boolean").fillna(False).astype(bool)
        )
        d["mtf_1d_bear"] = (
            d1.ichi_bear_state.reindex(d.index, method="ffill")
            .astype("boolean").fillna(False).astype(bool)
        )
        d["ichimoku_mtf_state"] = np.select(
            [
                d.ichi_bull_state & d.mtf_4h_bull & d.mtf_1d_bull,
                d.ichi_bear_state & d.mtf_4h_bear & d.mtf_1d_bear,
            ],
            [1, -1],
            default=0,
        )
        d["signal"] = np.select(
            [
                d.ichi_long & d.mtf_4h_bull & d.mtf_1d_bull,
                d.ichi_short & d.mtf_4h_bear & d.mtf_1d_bear,
            ],
            [1, -1],
            default=0,
        )
        d["ema_cross_signal"] = np.select(
            [d.ema50 > d.ema200, d.ema50 < d.ema200], [1, -1], default=0
        )
        prior_high = d.high.shift(1).rolling(20, min_periods=20).max()
        prior_low = d.low.shift(1).rolling(20, min_periods=20).min()
        d["donchian_signal"] = np.select(
            [d.close > prior_high, d.close < prior_low], [1, -1], default=0
        )
        donchian_events = pd.Series(
            np.select(
                [d.close > prior_high, d.close < prior_low],
                [1.0, -1.0],
                default=np.nan,
            ),
            index=d.index,
        )
        d["donchian_state"] = donchian_events.ffill().fillna(0).astype(int)
        d["volume_entry_gate"] = (
            d.volume_ratio20 >= float(parameters["volume_ratio_min"])
        ).fillna(False).astype(bool)
        d["ichimoku_mtf_volume_signal"] = np.where(
            (d.signal != 0) & (d.volume_ratio20 >= float(parameters["volume_ratio_min"])),
            d.signal,
            0,
        )
        d["buy_hold_signal"] = 1
        out[symbol] = d.reset_index(drop=True)
        hourly_rs[symbol] = d["rs_7d"].copy()

    if out:
        # Rank only synchronized, already-closed hourly observations. This avoids
        # leaking a future daily close into earlier hours of the same UTC day.
        rs_panel = pd.DataFrame(hourly_rs).sort_index().rank(axis=1, pct=True)
        for symbol, d in out.items():
            hourly_close = pd.to_datetime(
                d.timestamp_ms + 3_600_000, unit="ms", utc=True
            )
            daily_rank = rs_panel[symbol].reindex(hourly_close).to_numpy()
            d["cross_sectional_rs_rank"] = daily_rank
            d["rs_rank_signal"] = np.where(
                daily_rank >= 0.67, 1, np.where(daily_rank <= 0.33, -1, 0)
            )
            d["btc_regime"] = "UNAVAILABLE"
            if "BTC-USDT-SWAP" in out:
                btc = out["BTC-USDT-SWAP"].set_index(
                    pd.to_datetime(
                        out["BTC-USDT-SWAP"].timestamp_ms + 3_600_000,
                        unit="ms",
                        utc=True,
                    )
                )
                aligned = btc.ema50.reindex(hourly_close, method="ffill")
                aligned200 = btc.ema200.reindex(hourly_close, method="ffill")
                d["btc_regime"] = np.where(
                    aligned > aligned200,
                    "BULL",
                    np.where(aligned < aligned200, "BEAR", "TRANSITION"),
                )
            # V3 research lane: only permit asset trends aligned with the closed BTC regime.
            d["ichimoku_mtf_regime_state"] = np.select(
                [
                    (d["ichimoku_mtf_state"] > 0) & (d["btc_regime"] == "BULL"),
                    (d["ichimoku_mtf_state"] < 0) & (d["btc_regime"] == "BEAR"),
                ],
                [1, -1],
                default=0,
            )
    return out
