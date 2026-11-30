"""Fixed-rule walk-forward backtest with next-bar fills, ATR risk exits and costs."""
from __future__ import annotations
import numpy as np
import pandas as pd

ROUND_TRIP_COST = 0.0012
STOP_ATR = 1.5
TARGET_ATR = 2.25
BAR_MS = 3_600_000
HOURS_PER_YEAR = 24 * 365


def evaluate(
    frames: dict[str, pd.DataFrame],
    signal_col: str = "signal",
    risk_config: dict | None = None,
) -> dict:
    risk_config = risk_config or {
        "stop_atr_multiple": STOP_ATR,
        "target_atr_multiple": TARGET_ATR,
    }
    stop_atr = float(risk_config["stop_atr_multiple"])
    target_atr = float(risk_config["target_atr_multiple"])
    all_parts = []

    for symbol, frame in frames.items():
        d = frame.sort_values("timestamp_ms").copy()
        if signal_col not in d or "atr14" not in d:
            continue
        d["entered_signal"] = d[signal_col].shift(1).fillna(0).astype(int)
        d["atr_at_entry"] = d.atr14.shift(1)
        d["entry_price"] = d.open
        d["stop_distance"] = stop_atr * d.atr_at_entry
        d["target_distance"] = target_atr * d.atr_at_entry
        d["stop_hit"] = np.where(
            d.entered_signal > 0,
            d.low <= d.entry_price - d.stop_distance,
            np.where(
                d.entered_signal < 0,
                d.high >= d.entry_price + d.stop_distance,
                False,
            ),
        )
        d["target_hit"] = np.where(
            d.entered_signal > 0,
            d.high >= d.entry_price + d.target_distance,
            np.where(
                d.entered_signal < 0,
                d.low <= d.entry_price - d.target_distance,
                False,
            ),
        )
        # اگر حد ضرر و سود در یک کندل لمس شوند، حد ضرر مقدم است.
        d["gross_return"] = d.entered_signal * (d.close / d.open - 1.0)
        d.loc[d.stop_hit, "gross_return"] = (
            -d.loc[d.stop_hit, "stop_distance"] / d.loc[d.stop_hit, "entry_price"]
        )
        target_only = (~d.stop_hit) & d.target_hit
        d.loc[target_only, "gross_return"] = (
            d.loc[target_only, "target_distance"] / d.loc[target_only, "entry_price"]
        )
        d["net_return"] = d.gross_return - ROUND_TRIP_COST * (d.entered_signal != 0)
        d.loc[d.atr_at_entry.isna(), "entered_signal"] = 0
        d.loc[d.atr_at_entry.isna(), ["gross_return", "net_return"]] = 0.0
        d["symbol"] = symbol
        all_parts.append(
            d[
                [
                    "timestamp_ms",
                    "symbol",
                    "entered_signal",
                    "gross_return",
                    "net_return",
                    "stop_hit",
                    "target_hit",
                ]
            ]
        )

    if not all_parts or len(all_parts) != len(frames):
        return {
            "status": "UNAVAILABLE",
            "classification": "RESEARCH_ONLY",
            "reason": "incomplete_strategy_frames_or_atr",
            "funding_status": "UNAVAILABLE_NOT_INCLUDED",
            "brier_score": "UNAVAILABLE_NOT_CALIBRATED",
            "brier_status": "UNAVAILABLE_NOT_CALIBRATED",
            "dsr_status": "UNAVAILABLE_NOT_COMPUTED",
            "pbo_status": "UNAVAILABLE_NOT_COMPUTED",
        }

    all_data = pd.concat(all_parts, ignore_index=True).sort_values(
        ["timestamp_ms", "symbol"]
    )
    start = pd.to_datetime(int(all_data.timestamp_ms.min()), unit="ms", utc=True)
    end = pd.to_datetime(int(all_data.timestamp_ms.max()), unit="ms", utc=True)
    test_start = start + pd.DateOffset(months=6)
    fold_index = 0
    oos_parts = []
    folds = []

    while test_start < end:
        test_end = test_start + pd.DateOffset(months=2)
        times = pd.to_datetime(all_data.timestamp_ms, unit="ms", utc=True)
        test = all_data[(times >= test_start) & (times < test_end)].copy()
        if not test.empty:
            test["fold_index"] = fold_index
            oos_parts.append(test)
            folds.append(
                {
                    "fold": fold_index,
                    "train_context_start": start.isoformat(),
                    "train_context_end": test_start.isoformat(),
                    "test_start": test_start.isoformat(),
                    "test_end": test_end.isoformat(),
                    "test_rows": int(len(test)),
                    "parameter_fitting": "NONE_FIXED_PREREGISTERED_RULE",
                }
            )
        fold_index += 1
        test_start = test_start + pd.DateOffset(months=1)

    if not oos_parts:
        return {
            "status": "UNAVAILABLE",
            "classification": "RESEARCH_ONLY",
            "reason": "no_walk_forward_test_windows",
            "available_start": start.isoformat(),
            "available_end": end.isoformat(),
            "dsr_status": "UNAVAILABLE_NOT_COMPUTED",
            "pbo_status": "UNAVAILABLE_NOT_COMPUTED",
            "brier_status": "UNAVAILABLE_NOT_CALIBRATED",
            "funding_status": "UNAVAILABLE_NOT_INCLUDED",
        }

    oos = (
        pd.concat(oos_parts, ignore_index=True)
        .sort_values(["timestamp_ms", "symbol", "fold_index"])
        .drop_duplicates(["timestamp_ms", "symbol"], keep="last")
    )

    # Portfolio metrics use only timestamps where every registered asset has a candle.
    symbol_timestamps = [
        set(group.timestamp_ms.astype("int64").tolist())
        for _, group in oos.groupby("symbol")
    ]
    common_timestamps = (
        sorted(set.intersection(*symbol_timestamps)) if symbol_timestamps else []
    )
    if not common_timestamps or len(symbol_timestamps) != len(frames):
        return {
            "status": "UNAVAILABLE",
            "classification": "RESEARCH_ONLY",
            "reason": "no_complete_cross_sectional_oos_timestamps",
            "walk_forward_folds": folds,
            "funding_status": "UNAVAILABLE_NOT_INCLUDED",
            "brier_score": "UNAVAILABLE_NOT_CALIBRATED",
            "brier_status": "UNAVAILABLE_NOT_CALIBRATED",
            "dsr_status": "UNAVAILABLE_NOT_COMPUTED",
            "pbo_status": "UNAVAILABLE_NOT_COMPUTED",
        }

    expected_hours = (common_timestamps[-1] - common_timestamps[0]) // BAR_MS + 1
    complete_hourly_grid = len(common_timestamps) == expected_hours and all(
        b - a == BAR_MS for a, b in zip(common_timestamps, common_timestamps[1:])
    )

    trades = oos[
        (oos.entered_signal != 0) & (oos.timestamp_ms.isin(common_timestamps))
    ].copy()
    portfolio_returns = (
        trades.groupby("timestamp_ms").net_return.mean()
        .reindex(common_timestamps, fill_value=0.0)
        .sort_index()
    )
    equity = (1.0 + portfolio_returns).cumprod()
    drawdown = equity / equity.cummax() - 1.0
    max_drawdown = float(drawdown.min()) if len(drawdown) else None

    if trades.empty:
        return {
            "status": "NO_TRADES",
            "classification": "RESEARCH_ONLY",
            "trade_count": 0,
            "max_drawdown": max_drawdown,
            "max_drawdown_status": (
                "COMPLETE_HOURLY_GRID"
                if complete_hourly_grid
                else "OBSERVED_COMMON_TIMESTAMPS_PROXY"
            ),
            "sharpe": None,
            "sharpe_status": "UNAVAILABLE_NO_TRADES",
            "complete_hourly_grid": complete_hourly_grid,
            "oos_timestamp_count": len(common_timestamps),
            "walk_forward_folds": folds,
            "funding_status": "UNAVAILABLE_NOT_INCLUDED",
            "brier_score": "UNAVAILABLE_NOT_CALIBRATED",
            "brier_status": "UNAVAILABLE_NOT_CALIBRATED",
            "dsr_status": "UNAVAILABLE_NOT_COMPUTED",
            "pbo_status": "UNAVAILABLE_NOT_COMPUTED",
        }

    returns = trades.net_return.to_numpy(dtype=float)
    wins = returns[returns > 0]
    losses = -returns[returns < 0]
    profit_factor = float(wins.sum() / losses.sum()) if losses.sum() > 0 else None
    hourly_std = float(portfolio_returns.std(ddof=1)) if len(portfolio_returns) > 1 else 0.0
    sharpe = (
        float(portfolio_returns.mean() / hourly_std * np.sqrt(HOURS_PER_YEAR))
        if complete_hourly_grid and hourly_std > 0
        else None
    )
    sharpe_status = (
        "COMPUTED_COMPLETE_HOURLY_GRID"
        if sharpe is not None
        else (
            "UNDEFINED_ZERO_VARIANCE"
            if complete_hourly_grid and hourly_std == 0
            else "UNAVAILABLE_INCOMPLETE_HOURLY_GRID"
        )
    )

    return {
        "status": "COMPUTED",
        "classification": "RESEARCH_ONLY",
        "trade_count": int(len(trades)),
        "win_rate": float(np.mean(returns > 0)),
        "profit_factor": profit_factor,
        "mean_net_return": float(np.mean(returns)),
        "mean_net_return_per_trade": float(np.mean(returns)),
        "max_drawdown": max_drawdown,
        "max_drawdown_status": (
            "COMPLETE_HOURLY_GRID"
            if complete_hourly_grid
            else "OBSERVED_COMMON_TIMESTAMPS_PROXY"
        ),
        "sharpe": sharpe,
        "sharpe_status": sharpe_status,
        "sharpe_method": (
            "ANNUALIZED_HOURLY_1X_PORTFOLIO; EQUAL_WEIGHT_ACTIVE_SIGNALS; "
            "ZERO_RETURN_WHEN_NO_SIGNAL; REQUIRES_COMPLETE_COMMON_HOURLY_GRID"
        ),
        "complete_hourly_grid": complete_hourly_grid,
        "oos_timestamp_count": int(len(common_timestamps)),
        "oos_trade_timestamp_count": int(trades.timestamp_ms.nunique()),
        "walk_forward_folds": folds,
        "walk_forward_method": (
            "6m historical context / 2m test / 1m step; fixed preregistered rules; "
            "overlapping test predictions deduplicated by symbol/timestamp retaining latest fold"
        ),
        "parameter_tuning_on_test": False,
        "brier_score": "UNAVAILABLE_NOT_CALIBRATED",
        "brier_status": "UNAVAILABLE_NOT_CALIBRATED",
        "dsr_status": "UNAVAILABLE_NOT_COMPUTED",
        "pbo_status": "UNAVAILABLE_NOT_COMPUTED",
        "risk_model": {
            "atr_period": 14,
            "stop_distance_atr": stop_atr,
            "target_distance_atr": target_atr,
            "nominal_reward_risk": target_atr / stop_atr,
            "same_bar_stop_and_target": "STOP_FIRST_CONSERVATIVE",
        },
        "portfolio_model": (
            "1x total notional split equally across simultaneous active positions; "
            "zero return when no signal; no leverage"
        ),
        "costs": {
            "fee_pct_per_side": 0.04,
            "slippage_pct_per_side": 0.02,
            "round_trip_pct": 0.12,
        },
        "funding_status": "UNAVAILABLE_NOT_INCLUDED",
        "execution_model": "NEXT_BAR_OPEN_WITH_ATR_STOP_TARGET_ONE_BAR_MAX_HOLD_PROXY",
        "trades": trades[
            [
                "timestamp_ms",
                "symbol",
                "entered_signal",
                "gross_return",
                "net_return",
                "stop_hit",
                "target_hit",
                "fold_index",
            ]
        ].to_dict(orient="records"),
        "limitations": [
            "No funding deducted; this is not fully net of perpetual carry.",
            "No bid/ask or market-impact replay; slippage is a fixed conservative proxy.",
            "One-bar maximum holding is a research execution proxy, not a production order-fill model.",
            "Sharpe is unavailable unless all nine assets share a complete hourly OOS timestamp grid.",
            "DSR and PBO are explicitly unavailable; no multiple-testing or CSCV estimate is claimed.",
            "Single-venue OHLCV; RESEARCH_ONLY, not production evidence.",
        ],
    }
