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

    # Only score complete two-month OOS windows. Timestamps are candle opens,
    # so the exclusive data boundary is one bar after the final available candle.
    data_end_exclusive = end + pd.Timedelta(milliseconds=BAR_MS)
    while test_start + pd.DateOffset(months=2) <= data_end_exclusive:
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
                    "test_window_complete": True,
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
    if include_return_series:
        result["portfolio_return_series"] = [
            {"timestamp_ms": int(timestamp), "return": float(value)}
            for timestamp, value in portfolio_returns.items()
        ]
    return result


def evaluate_stateful(
    frames: dict[str, pd.DataFrame],
    state_col: str,
    entry_gate_col: str | None = None,
    risk_config: dict | None = None,
    hold_to_test_end: bool = False,
    include_return_series: bool = False,
) -> dict:
    """Walk-forward stateful simulation; optional unbracketed test-window Buy & Hold baseline."""
    risk_config = risk_config or {
        "stop_atr_multiple": STOP_ATR,
        "target_atr_multiple": TARGET_ATR,
    }
    stop_atr = float(risk_config["stop_atr_multiple"])
    target_atr = float(risk_config["target_atr_multiple"])
    if not frames:
        return {
            "status": "UNAVAILABLE",
            "classification": "RESEARCH_ONLY",
            "reason": "empty_asset_frames",
        }
    for symbol, frame in frames.items():
        if state_col not in frame or "atr14" not in frame:
            return {
                "status": "UNAVAILABLE",
                "classification": "RESEARCH_ONLY",
                "reason": f"missing_state_or_atr:{symbol}:{state_col}",
            }
        if entry_gate_col and entry_gate_col not in frame:
            return {
                "status": "UNAVAILABLE",
                "classification": "RESEARCH_ONLY",
                "reason": f"missing_entry_gate:{symbol}:{entry_gate_col}",
            }

    interval_candidates = set()
    irregular_interval_symbols = []
    for symbol, frame in frames.items():
        timestamps_for_symbol = np.sort(frame.timestamp_ms.astype("int64").unique())
        differences = np.diff(timestamps_for_symbol)
        if len(differences) == 0:
            continue
        values, counts = np.unique(differences, return_counts=True)
        inferred_interval = int(values[int(np.argmax(counts))])
        if np.any(differences != inferred_interval):
            irregular_interval_symbols.append(symbol)
        interval_candidates.add(inferred_interval)
    if len(interval_candidates) != 1:
        return {
            "status": "UNAVAILABLE",
            "classification": "RESEARCH_ONLY",
            "reason": "cross_asset_bar_interval_mismatch",
        }
    bar_interval_ms = int(next(iter(interval_candidates)))
    all_timestamps = [
        int(ts)
        for frame in frames.values()
        for ts in frame.timestamp_ms.tolist()
    ]
    start = pd.to_datetime(min(all_timestamps), unit="ms", utc=True)
    end = pd.to_datetime(max(all_timestamps), unit="ms", utc=True)
    test_start = start + pd.DateOffset(months=6)
    fold_index = 0
    fold_rows = []
    bar_records = []
    trade_records = []

    def close_trade(position, exit_price, exit_ts, reason, current_fold):
        side = int(position["side"])
        gross = side * (float(exit_price) / float(position["entry_price"]) - 1.0)
        return {
            "symbol": position["symbol"],
            "direction": "LONG" if side > 0 else "SHORT",
            "entry_timestamp_ms": int(position["entry_timestamp_ms"]),
            "exit_timestamp_ms": int(exit_ts),
            "entry_price": float(position["entry_price"]),
            "exit_price": float(exit_price),
            "gross_return": float(gross),
            "net_return": float(gross - ROUND_TRIP_COST),
            # Timestamp deltas are milliseconds; divide by one hour, not bar width.
            "holding_hours": max(
                1.0,
                (int(exit_ts) - int(position["entry_timestamp_ms"])) / BAR_MS,
            ),
            "exit_reason": reason,
            "fold_index": int(current_fold),
        }

    # Reject partial trailing test windows; candle timestamps mark interval opens.
    data_end_exclusive = end + pd.Timedelta(milliseconds=bar_interval_ms)
    while test_start + pd.DateOffset(months=2) <= data_end_exclusive:
        test_end = test_start + pd.DateOffset(months=2)
        next_test_start = test_start + pd.DateOffset(months=1)
        # When a later fold exists, it owns the overlapping month under the
        # preregistered LATEST_FOLD_WINS policy. Score only this fold's unique
        # OOS interval; the final fold owns its full two-month test window.
        next_fold_complete = (
            next_test_start + pd.DateOffset(months=2) <= data_end_exclusive
        )
        ownership_end = next_test_start if next_fold_complete else test_end
        fold_trade_count = 0
        fold_row_count = 0

        for symbol, raw in frames.items():
            d = raw.sort_values("timestamp_ms").reset_index(drop=True)
            times = pd.to_datetime(d.timestamp_ms, unit="ms", utc=True)
            indices = np.flatnonzero(((times >= test_start) & (times < ownership_end)).to_numpy())
            if len(indices) == 0:
                continue

            position = None
            blocked_state = 0
            symbol_rows = []

            for i in indices:
                if i == 0:
                    continue
                previous = d.iloc[i - 1]
                row = d.iloc[i]
                previous_state = previous[state_col]
                desired_state = (
                    int(np.sign(float(previous_state)))
                    if pd.notna(previous_state)
                    else 0
                )
                entry_allowed = True
                if entry_gate_col:
                    gate_value = previous[entry_gate_col]
                    entry_allowed = bool(gate_value) if pd.notna(gate_value) else False

                open_price = float(row.open)
                high_price = float(row.high)
                low_price = float(row.low)
                close_price = float(row.close)
                previous_close = float(previous.close)
                timestamp_ms = int(row.timestamp_ms)
                bar_return = 0.0
                closed_this_bar = False

                if position is not None:
                    side = int(position["side"])
                    if hold_to_test_end:
                        # Buy & Hold ignores strategy state and ATR brackets until the test-window close.
                        bar_return = side * (close_price / previous_close - 1.0)
                    else:
                        stop_price = float(position["stop_price"])
                        target_price = float(position["target_price"])

                        if desired_state != side:
                            exit_price = open_price
                            bar_return = side * (exit_price / previous_close - 1.0) - ROUND_TRIP_COST
                            trade_records.append(
                                close_trade(position, exit_price, timestamp_ms, "STATE_EXIT_AT_OPEN", fold_index)
                            )
                            position = None
                            closed_this_bar = True
                        else:
                            gap_stop = (
                                open_price <= stop_price if side > 0 else open_price >= stop_price
                            )
                            gap_target = (
                                open_price >= target_price if side > 0 else open_price <= target_price
                            )
                            if gap_stop or gap_target:
                                exit_price = open_price
                                reason = "GAP_STOP" if gap_stop else "GAP_TARGET"
                                bar_return = side * (exit_price / previous_close - 1.0) - ROUND_TRIP_COST
                                trade_records.append(
                                    close_trade(position, exit_price, timestamp_ms, reason, fold_index)
                                )
                                blocked_state = side if gap_stop else 0
                                position = None
                                closed_this_bar = True
                            else:
                                stop_hit = (
                                    low_price <= stop_price if side > 0 else high_price >= stop_price
                                )
                                target_hit = (
                                    high_price >= target_price if side > 0 else low_price <= target_price
                                )
                                if stop_hit or target_hit:
                                    # Conservative intrabar ambiguity: stop wins.
                                    exit_price = stop_price if stop_hit else target_price
                                    reason = "ATR_STOP" if stop_hit else "ATR_TARGET"
                                    bar_return = side * (exit_price / previous_close - 1.0) - ROUND_TRIP_COST
                                    trade_records.append(
                                        close_trade(position, exit_price, timestamp_ms, reason, fold_index)
                                    )
                                    blocked_state = side if stop_hit else 0
                                    position = None
                                    closed_this_bar = True
                                else:
                                    bar_return = side * (close_price / previous_close - 1.0)

                if position is None and not closed_this_bar:
                    if desired_state == 0:
                        blocked_state = 0
                    elif blocked_state != 0 and desired_state != blocked_state:
                        blocked_state = 0

                    if desired_state != 0 and desired_state != blocked_state and entry_allowed:
                        side = desired_state
                        entry_price = open_price
                        if hold_to_test_end:
                            new_position = {
                                "symbol": symbol,
                                "side": side,
                                "entry_timestamp_ms": timestamp_ms,
                                "entry_price": entry_price,
                                "stop_price": 0.0,
                                "target_price": 0.0,
                            }
                            bar_return = side * (close_price / entry_price - 1.0)
                            position = new_position
                        else:
                            atr_value = previous.atr14
                            if pd.notna(atr_value) and float(atr_value) > 0.0:
                                stop_price = entry_price - side * stop_atr * float(atr_value)
                                target_price = entry_price + side * target_atr * float(atr_value)
                                new_position = {
                                    "symbol": symbol,
                                    "side": side,
                                    "entry_timestamp_ms": timestamp_ms,
                                    "entry_price": entry_price,
                                    "stop_price": stop_price,
                                    "target_price": target_price,
                                }
                                stop_hit = (
                                    low_price <= stop_price if side > 0 else high_price >= stop_price
                                )
                                target_hit = (
                                    high_price >= target_price if side > 0 else low_price <= target_price
                                )
                                if stop_hit or target_hit:
                                    exit_price = stop_price if stop_hit else target_price
                                    reason = "ATR_STOP_SAME_BAR" if stop_hit else "ATR_TARGET_SAME_BAR"
                                    bar_return = side * (exit_price / entry_price - 1.0) - ROUND_TRIP_COST
                                    trade_records.append(
                                        close_trade(new_position, exit_price, timestamp_ms, reason, fold_index)
                                    )
                                    blocked_state = side if stop_hit else 0
                                    closed_this_bar = True
                                else:
                                    bar_return = side * (close_price / entry_price - 1.0)
                                    position = new_position

                symbol_rows.append(
                    {
                        "timestamp_ms": timestamp_ms,
                        "symbol": symbol,
                        "bar_return": float(bar_return),
                        "fold_index": fold_index,
                    }
                )

            if position is not None and symbol_rows:
                last_row = d[d.timestamp_ms == symbol_rows[-1]["timestamp_ms"]].iloc[0]
                exit_price = float(last_row.close)
                trade_records.append(
                    close_trade(
                        position,
                        exit_price,
                        int(last_row.timestamp_ms),
                        (
                            "TEST_WINDOW_END"
                            if hold_to_test_end
                            else "OOS_OWNERSHIP_WINDOW_END"
                        ),
                        fold_index,
                    )
                )
                symbol_rows[-1]["bar_return"] -= ROUND_TRIP_COST

            bar_records.extend(symbol_rows)
            fold_trade_count += sum(
                1 for trade in trade_records
                if trade["fold_index"] == fold_index and trade["symbol"] == symbol
            )
            fold_row_count += len(symbol_rows)

        fold_trades = [
            trade for trade in trade_records if trade["fold_index"] == fold_index
        ]
        fold_net = np.asarray([trade["net_return"] for trade in fold_trades], dtype=float)
        fold_wins = fold_net[fold_net > 0.0]
        fold_losses = -fold_net[fold_net < 0.0]
        fold_rows.append(
            {
                "fold": fold_index,
                "train_context_start": start.isoformat(),
                "train_context_end": test_start.isoformat(),
                "test_start": test_start.isoformat(),
                "test_end": test_end.isoformat(),
                "test_window_complete": True,
                "scored_oos_start": test_start.isoformat(),
                "scored_oos_end": ownership_end.isoformat(),
                "oos_ownership_policy": "LATEST_FOLD_WINS_UNIQUE_INTERVAL",
                "test_rows": int(fold_row_count),
                "scored_unique_oos_rows": int(fold_row_count),
                "closed_trades": int(fold_trade_count),
                "trade_win_rate": float(np.mean(fold_net > 0.0)) if len(fold_net) else None,
                "trade_profit_factor": (
                    float(fold_wins.sum() / fold_losses.sum()) if fold_losses.sum() > 0.0 else None
                ),
                "trade_mean_net_return": float(np.mean(fold_net)) if len(fold_net) else None,
                "parameter_fitting": "NONE_FIXED_PREREGISTERED_RULE",
            }
        )
        fold_index += 1
        test_start = test_start + pd.DateOffset(months=1)

    if not bar_records:
        return {
            "status": "UNAVAILABLE",
            "classification": "RESEARCH_ONLY",
            "reason": "no_stateful_walk_forward_bars",
            "funding_status": "UNAVAILABLE_NOT_INCLUDED",
            "brier_status": "UNAVAILABLE_NOT_CALIBRATED",
            "dsr_status": "UNAVAILABLE_NOT_COMPUTED",
            "pbo_status": "UNAVAILABLE_NOT_COMPUTED",
        }

    bars = pd.DataFrame(bar_records)
    # For overlapping 2m test windows, retain the latest fold's OOS prediction per asset/hour.
    bars = (
        bars.sort_values(["timestamp_ms", "symbol", "fold_index"])
        .drop_duplicates(["timestamp_ms", "symbol"], keep="last")
    )
    # A portfolio timestamp is valid only when every registered asset has a
    # bar. Averaging the available subset would silently overweight assets
    # whose feeds happened to be present at that timestamp.
    symbol_timestamps = [
        set(group.timestamp_ms.astype("int64").tolist())
        for _, group in bars.groupby("symbol")
    ]
    union_timestamps = set(bars.timestamp_ms.astype("int64").tolist())
    common_timestamps = (
        set.intersection(*symbol_timestamps) if len(symbol_timestamps) == len(frames) else set()
    )
    if not common_timestamps:
        return {
            "status": "UNAVAILABLE",
            "classification": "RESEARCH_ONLY",
            "reason": "no_complete_cross_sectional_stateful_oos_timestamps",
            "walk_forward_folds": fold_rows,
            "funding_status": "UNAVAILABLE_NOT_INCLUDED",
            "brier_status": "UNAVAILABLE_NOT_CALIBRATED",
            "dsr_status": "UNAVAILABLE_NOT_COMPUTED",
            "pbo_status": "UNAVAILABLE_NOT_COMPUTED",
        }
    bars = bars[bars.timestamp_ms.astype("int64").isin(common_timestamps)].copy()
    portfolio_returns = bars.groupby("timestamp_ms").bar_return.mean().sort_index()
    timestamps = portfolio_returns.index.astype("int64").tolist()
    expected_bars = (timestamps[-1] - timestamps[0]) // bar_interval_ms + 1
    common_timestamp_coverage_pct = (
        100.0 * len(common_timestamps) / len(union_timestamps)
        if union_timestamps else 0.0
    )
    complete_bar_grid = (
        not irregular_interval_symbols and
        len(timestamps) == expected_bars and
        all(b - a == bar_interval_ms for a, b in zip(timestamps, timestamps[1:])) and
        common_timestamp_coverage_pct >= 99.9999
    )
    complete_hourly_grid = complete_bar_grid and bar_interval_ms == BAR_MS
    equity = (1.0 + portfolio_returns).cumprod()
    drawdown = equity / equity.cummax() - 1.0
    max_drawdown = float(drawdown.min()) if len(drawdown) else None

    trades = pd.DataFrame(trade_records)
    if not trades.empty:
        trades = (
            trades.sort_values(["symbol", "entry_timestamp_ms", "fold_index"])
            .drop_duplicates(["symbol", "entry_timestamp_ms"], keep="last")
            .sort_values(["exit_timestamp_ms", "symbol"])
        )
        net_returns = trades.net_return.to_numpy(dtype=float)
        wins = net_returns[net_returns > 0]
        losses = -net_returns[net_returns < 0]
        profit_factor = float(wins.sum() / losses.sum()) if losses.sum() > 0 else None
        win_rate = float(np.mean(net_returns > 0))
        mean_net_return = float(np.mean(net_returns))
        mean_holding_hours = float(trades.holding_hours.mean())
        trade_count = int(len(trades))
    else:
        profit_factor = None
        win_rate = None
        mean_net_return = None
        mean_holding_hours = None
        trade_count = 0

    hourly_std = float(portfolio_returns.std(ddof=1)) if len(portfolio_returns) > 1 else 0.0
    periods_per_year = (HOURS_PER_YEAR * BAR_MS) / bar_interval_ms
    sharpe = (
        float(portfolio_returns.mean() / hourly_std * np.sqrt(periods_per_year))
        if complete_bar_grid and hourly_std > 0
        else None
    )
    sharpe_status = (
        ("COMPUTED_COMPLETE_HOURLY_GRID" if complete_hourly_grid else "COMPUTED_COMPLETE_BAR_GRID")
        if sharpe is not None
        else (
            "UNDEFINED_ZERO_VARIANCE"
            if complete_bar_grid and hourly_std == 0
            else (
                "UNAVAILABLE_INCOMPLETE_HOURLY_GRID"
                if bar_interval_ms == BAR_MS
                else "UNAVAILABLE_INCOMPLETE_BAR_GRID"
            )
        )
    )

    result = {
        "status": "COMPUTED" if trade_count else "NO_TRADES",
        "classification": "RESEARCH_ONLY",
        "trade_count": trade_count,
        "win_rate": win_rate,
        "profit_factor": profit_factor,
        "mean_net_return": mean_net_return,
        "mean_holding_hours": mean_holding_hours,
        "max_drawdown": max_drawdown,
        "max_drawdown_status": (
            ("COMPLETE_HOURLY_GRID" if complete_hourly_grid else "COMPLETE_BAR_GRID")
            if complete_bar_grid
            else "OBSERVED_BAR_GRID_PROXY"
        ),
        "sharpe": sharpe,
        "sharpe_status": sharpe_status,
        "bar_interval_ms": bar_interval_ms,
        "bar_interval_hours": bar_interval_ms / 3_600_000.0,
        "irregular_interval_symbols": irregular_interval_symbols,
        "complete_bar_grid": complete_bar_grid,
        "complete_hourly_grid": complete_hourly_grid,
        "oos_timestamp_count": int(len(portfolio_returns)),
        "oos_common_timestamp_coverage_pct": round(common_timestamp_coverage_pct, 4),
        "walk_forward_folds": fold_rows,
        "walk_forward_method": (
            "6m context / 2m test / 1m step; stateful next-bar-open execution; "
            "each fold scores only its unique OOS ownership interval under LATEST_FOLD_WINS; "
            "the final fold scores its full two-month window; no duplicate OOS bars or trade lifecycles"
        ),
        "parameter_tuning_on_test": False,
        "risk_model": (
            {"mode": "UNBRACKETED_BUY_AND_HOLD_TEST_WINDOW"}
            if hold_to_test_end
            else {
                "atr_period": 14,
                "stop_distance_atr": stop_atr,
                "target_distance_atr": target_atr,
                "nominal_reward_risk": target_atr / stop_atr,
                "same_bar_stop_and_target": "STOP_FIRST_CONSERVATIVE",
            }
        ),
        "portfolio_model": (
            "FIXED_1_OVER_N_ASSET_SLOTS; equal weight across the 9 registered symbols; "
            "cash when no position; no leverage"
        ),
        "costs": {
            "fee_pct_per_side": 0.04,
            "slippage_pct_per_side": 0.02,
            "round_trip_pct": 0.12,
        },
        "funding_status": "UNAVAILABLE_NOT_INCLUDED",
        "brier_score": "UNAVAILABLE_NOT_CALIBRATED",
        "brier_status": "UNAVAILABLE_NOT_CALIBRATED",
        "dsr_status": "UNAVAILABLE_NOT_COMPUTED",
        "pbo_status": "UNAVAILABLE_NOT_COMPUTED",
        "execution_model": (
            "BUY_AND_HOLD_NEXT_BAR_OPEN_TO_TEST_WINDOW_END_NO_STOPS_NO_STATE_EXIT"
            if hold_to_test_end
            else (
                "STATEFUL_NEXT_BAR_OPEN; ATR_STOP_TARGET; EXIT_ON_NEUTRAL_OR_OPPOSITE_STATE; "
                "GAP_AWARE; FORCE_CLOSE_AT_UNIQUE_OOS_OWNERSHIP_WINDOW_END"
            )
        ),
        "trades": trades.to_dict(orient="records") if not trades.empty else [],
        "limitations": [
            "No funding deducted; this is not fully net of perpetual carry.",
            "No bid/ask or market-impact replay; slippage is a fixed conservative proxy.",
            "One fixed 1/N notional slot per asset; no leverage, liquidation or margin simulation.",
            "DSR and PBO are explicitly unavailable; no multiple-testing or CSCV estimate is claimed.",
            "Brier score is unavailable until calibrated probabilities and outcomes exist.",
            "Single-venue OHLCV; RESEARCH_ONLY, not production evidence.",
        ],
    }
    if include_return_series:
        result["portfolio_return_series"] = [
            {"timestamp_ms": int(timestamp), "return": float(value)}
            for timestamp, value in portfolio_returns.items()
        ]
    return result
