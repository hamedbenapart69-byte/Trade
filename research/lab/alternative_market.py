"""RESEARCH_ONLY alternative-market acquisition and matched spot/perpetual evaluation."""
from __future__ import annotations

import json
import hashlib
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone
from pathlib import Path

import numpy as np
import pandas as pd

from .data import fetch_instrument, quality_report
from .preregistration import UNIVERSE

SPOT_INSTRUMENTS = {canonical: canonical.removesuffix("-SWAP") for canonical in UNIVERSE}
SPOT_ARTIFACT_TYPE = "cfss_research_spot_ohlcv_v1"


def rsi_mean_reversion_state(rsi: pd.Series) -> np.ndarray:
    """Long-only RSI(14) state: enter cross-up 30, exit cross-up 70."""
    state = np.zeros(len(rsi), dtype=int)
    active = 0
    for index in range(1, len(rsi)):
        previous_rsi = rsi.iloc[index - 1]
        current_rsi = rsi.iloc[index]
        if pd.notna(previous_rsi) and pd.notna(current_rsi):
            if active == 0 and float(previous_rsi) < 30.0 <= float(current_rsi):
                active = 1 if float(current_rsi) < 70.0 else 0
            elif active == 1 and float(previous_rsi) < 70.0 <= float(current_rsi):
                active = 0
        state[index] = active
    return state
HOUR_MS = 3_600_000


def fetch_spot_universe(start_ms: int, end_ms: int) -> dict:
    """Fetch exactly nine spot pairs without mixing them with perpetual data."""
    if start_ms >= end_ms or start_ms % HOUR_MS or end_ms % HOUR_MS:
        raise ValueError("invalid_hour_aligned_spot_time_range")

    def fetch_one(item: tuple[str, str]) -> tuple[str, list[dict], str | None]:
        canonical, spot_inst_id = item
        try:
            return canonical, fetch_instrument(spot_inst_id, start_ms, end_ms, market_type="SPOT"), None
        except Exception as exc:
            return canonical, [], f"{type(exc).__name__}:{str(exc)[:300]}"

    with ThreadPoolExecutor(max_workers=min(8, len(SPOT_INSTRUMENTS))) as executor:
        fetched = list(executor.map(fetch_one, SPOT_INSTRUMENTS.items()))
    instruments = {canonical: rows for canonical, rows, _ in fetched}
    fetch_errors = {canonical: error for canonical, _, error in fetched if error is not None}
    return {
        "artifact_type": SPOT_ARTIFACT_TYPE,
        "classification": "RESEARCH_ONLY",
        "provider": "OKX_PUBLIC_SPOT_MARKET_DATA",
        "market_type": "SPOT",
        "venue": "OKX",
        "bar": "1H",
        "start_ms": start_ms,
        "end_ms": end_ms,
        "retrieved_at_utc": datetime.now(timezone.utc).isoformat(),
        "instrument_mapping": SPOT_INSTRUMENTS,
        "fetch_errors": fetch_errors,
        "instruments": instruments,
    }


def spot_quality_report(dataset: dict, now_ms: int | None = None) -> dict:
    """Apply identical OHLCV quality rules while retaining spot market scope."""
    if (
        dataset.get("classification") != "RESEARCH_ONLY"
        or dataset.get("artifact_type") != SPOT_ARTIFACT_TYPE
        or dataset.get("provider") != "OKX_PUBLIC_SPOT_MARKET_DATA"
        or dataset.get("market_type") != "SPOT"
        or dataset.get("venue") != "OKX"
        or dataset.get("instrument_mapping") != SPOT_INSTRUMENTS
    ):
        raise ValueError("spot_dataset_contract_mismatch")
    report = quality_report(dataset, now_ms=now_ms)
    wrong_instrument_rows = 0
    out_of_window_rows = 0
    for canonical in UNIVERSE:
        rows = dataset.get("instruments", {}).get(canonical, [])
        wrong = sum(
            1 for row in rows
            if row.get("instrument_id") != SPOT_INSTRUMENTS[canonical]
        )
        outside = sum(
            1 for row in rows
            if not (dataset["start_ms"] <= int(row["timestamp_ms"]) < dataset["end_ms"])
        )
        wrong_instrument_rows += wrong
        out_of_window_rows += outside
        report["instruments"][canonical]["wrong_instrument_rows"] = wrong
        report["instruments"][canonical]["out_of_window_rows"] = outside
        if wrong or outside:
            report["instruments"][canonical]["status"] = "DEGRADED"

    if (
        wrong_instrument_rows
        or out_of_window_rows
        or dataset.get("fetch_errors")
    ):
        report["status"] = "DEGRADED"

    # Include market type and explicit spot-pair mapping in the stable content hash.
    content_payload = {
        "provider": dataset["provider"],
        "market_type": dataset["market_type"],
        "venue": dataset["venue"],
        "bar": dataset["bar"],
        "start_ms": dataset["start_ms"],
        "end_ms": dataset["end_ms"],
        "instrument_mapping": dataset["instrument_mapping"],
        "instruments": dataset["instruments"],
    }
    report["market_data_sha256"] = hashlib.sha256(
        json.dumps(content_payload, sort_keys=True, separators=(",", ":")).encode("utf-8")
    ).hexdigest()
    report["provider"] = "OKX_PUBLIC_SPOT_MARKET_DATA"
    report["market_type"] = "SPOT"
    report["wrong_instrument_rows"] = wrong_instrument_rows
    report["out_of_window_rows"] = out_of_window_rows
    report["limitations"] = [
        "Spot market data from OKX only; not an independent second provider.",
        "Spot volume is quote volume; no perpetual funding or open interest is included.",
        "Research-only; no production eligibility or Stage 2 promotion is implied.",
    ]
    return report


def save_spot_dataset(dataset: dict, path: str | Path) -> None:
    target = Path(path)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(
        json.dumps(dataset, allow_nan=False, separators=(",", ":")) + "\n",
        encoding="utf-8",
    )


def load_spot_dataset(path: str | Path) -> dict:
    dataset = json.loads(Path(path).read_text(encoding="utf-8"))
    if (
        dataset.get("classification") != "RESEARCH_ONLY"
        or dataset.get("artifact_type") != SPOT_ARTIFACT_TYPE
        or dataset.get("market_type") != "SPOT"
    ):
        raise ValueError("not_a_research_spot_dataset")
    return dataset


def evaluate_spot_alternative(
    perpetual_dataset: dict,
    spot_dataset: dict,
    registration: dict,
    pbo_registration: dict,
    dsr_registration: dict | None = None,
) -> dict:
    """Evaluate the fixed 4H long-only rule and its registered CSCV selection family."""
    from .backtest import evaluate_stateful
    from .pbo import compute_pbo_cscv
    from .dsr import compute_dsr
    from .timeframes import add_timeframe_context, resample_complete_bars

    if registration.get("registration_id") != "innovation-alternative-market-v1":
        raise ValueError("invalid_alternative_market_registration")
    if pbo_registration.get("registration_id") != "pbo-cscv-v1.1":
        raise ValueError("invalid_pbo_registration")
    if dsr_registration is not None and dsr_registration.get("registration_id") != "dsr-cscv-v1.0":
        raise ValueError("invalid_dsr_registration")
    if spot_dataset.get("market_type") != "SPOT":
        raise ValueError("alternative_market_requires_spot_dataset")
    if (
        perpetual_dataset.get("start_ms") != spot_dataset.get("start_ms")
        or perpetual_dataset.get("end_ms") != spot_dataset.get("end_ms")
    ):
        raise ValueError("spot_perpetual_window_mismatch")
    reference = registration.get("source_dataset", {})
    pbo_source = pbo_registration.get("source_window", {})
    if (
        perpetual_dataset.get("provider") != "OKX_PUBLIC_MARKET_DATA"
        or perpetual_dataset.get("bar") != "1H"
        or spot_dataset.get("provider") != "OKX_PUBLIC_SPOT_MARKET_DATA"
        or spot_dataset.get("venue") != "OKX"
        or spot_dataset.get("artifact_type") != SPOT_ARTIFACT_TYPE
        or spot_dataset.get("bar") != "1H"
        or spot_dataset.get("instrument_mapping") != SPOT_INSTRUMENTS
        or perpetual_dataset.get("start_ms") != reference.get("start_ms")
        or perpetual_dataset.get("end_ms") != reference.get("end_ms")
        or perpetual_dataset.get("start_ms") != pbo_source.get("start_ms")
        or perpetual_dataset.get("end_ms") != pbo_source.get("end_ms")
        or set(perpetual_dataset.get("instruments", {})) != set(UNIVERSE)
        or set(spot_dataset.get("instruments", {})) != set(UNIVERSE)
    ):
        raise ValueError("alternative_market_source_contract_mismatch")

    from .data import quality_report
    perp_quality = quality_report(perpetual_dataset, now_ms=perpetual_dataset["end_ms"])
    spot_quality = spot_quality_report(spot_dataset, now_ms=spot_dataset["end_ms"])
    if perp_quality.get("status") != "PASS" or spot_quality.get("status") != "PASS":
        raise ValueError("alternative_market_data_quality_not_pass")
    if (
        perp_quality.get("market_data_sha256") != pbo_source.get("perpetual_market_data_sha256")
        or spot_quality.get("market_data_sha256") != pbo_source.get("spot_market_data_sha256")
    ):
        raise ValueError("pbo_registration_dataset_hash_mismatch")

    expected_candidates = [
        "ICHIMOKU_MTF_LONG_ONLY",
        "EMA50_200_LONG_ONLY",
        "DONCHIAN20_LONG_ONLY",
        "CROSS_SECTIONAL_RS_TOP_THIRD",
        "RSI14_MEAN_REVERSION_LONG_ONLY",
        "BUY_AND_HOLD_LONG_ONLY",
    ]
    if pbo_registration.get("candidate_universe", {}).get("candidates") != expected_candidates:
        raise ValueError("pbo_candidate_universe_mismatch")
    if dsr_registration is not None:
        dsr_method = dsr_registration.get("method", {})
        dsr_source = dsr_registration.get("source_window", {})
        if (
            dsr_method.get("candidate_count") != len(expected_candidates)
            or dsr_method.get("target_candidate") != "ICHIMOKU_MTF_LONG_ONLY"
            or dsr_source.get("start_ms") != pbo_source.get("start_ms")
            or dsr_source.get("end_ms") != pbo_source.get("end_ms")
            or dsr_source.get("perpetual_market_data_sha256") != pbo_source.get("perpetual_market_data_sha256")
            or dsr_source.get("spot_market_data_sha256") != pbo_source.get("spot_market_data_sha256")
        ):
            raise ValueError("dsr_registration_source_or_candidate_mismatch")
    method = pbo_registration.get("method", {})
    if method.get("name") != "CSCV_HALF_SPLITS_LOGIT_RELATIVE_OOS_RANK":
        raise ValueError("unsupported_pbo_method")

    constants = registration["fixed_indicator_constants"]
    acceptance = registration["validation"]["acceptance"]
    risk_config = {
        "stop_atr_multiple": float(constants["stop_atr_multiple"]),
        "target_atr_multiple": float(constants["target_atr_multiple"]),
    }

    def evaluate_market(dataset: dict, market_label: str) -> dict:
        raw_frames = {
            symbol: pd.DataFrame(rows)
            for symbol, rows in dataset["instruments"].items()
        }
        four_hour = resample_complete_bars(raw_frames, 1, 4)
        features = add_timeframe_context(four_hour, 4, 24, constants)

        # Candidate 1: fixed Ichimoku MTF state, long-only.
        for frame in features.values():
            frame["ICHIMOKU_MTF_LONG_ONLY"] = np.where(
                frame["ichimoku_mtf_state"].astype(float) > 0.0, 1, 0
            )
            # Candidate 2: 4H EMA 50/200 trend state, long-only.
            frame["EMA50_200_LONG_ONLY"] = np.where(
                frame["ema50"] > frame["ema200"], 1, 0
            )
            # Candidate 3: 20-bar Donchian breakout state, long-only.
            prior_high = frame["high"].shift(1).rolling(20, min_periods=20).max()
            prior_low = frame["low"].shift(1).rolling(20, min_periods=20).min()
            donchian_state = np.zeros(len(frame), dtype=int)
            active = 0
            for index in range(len(frame)):
                close_value = float(frame.iloc[index]["close"])
                high_value = prior_high.iloc[index]
                low_value = prior_low.iloc[index]
                if pd.notna(high_value) and close_value > float(high_value):
                    active = 1
                elif pd.notna(low_value) and close_value < float(low_value):
                    active = 0
                donchian_state[index] = active
            frame["DONCHIAN20_LONG_ONLY"] = donchian_state

            # Candidate 5: RSI(14) mean-reversion baseline, enter cross-up 30,
            # exit cross-up 70. State is known only at the completed 4H close.
            delta = frame["close"].diff()
            gains = delta.clip(lower=0.0).ewm(alpha=1.0 / 14.0, adjust=False, min_periods=14).mean()
            losses = (-delta.clip(upper=0.0)).ewm(alpha=1.0 / 14.0, adjust=False, min_periods=14).mean()
            relative_strength = gains / losses.replace(0.0, np.nan)
            rsi = 100.0 - (100.0 / (1.0 + relative_strength))
            rsi = rsi.mask((losses == 0.0) & (gains > 0.0), 100.0)
            rsi = rsi.mask((gains == 0.0) & (losses > 0.0), 0.0)
            rsi = rsi.mask((gains == 0.0) & (losses == 0.0), 50.0)
            frame["RSI14_MEAN_REVERSION_LONG_ONLY"] = rsi_mean_reversion_state(rsi)
            # Candidate 6: unbracketed Buy & Hold baseline.
            frame["BUY_AND_HOLD_LONG_ONLY"] = 1

        # Candidate 4: cross-sectional top-third 7-day relative strength.
        rs_panel = {}
        for symbol, frame in features.items():
            rs_panel[symbol] = pd.Series(
                frame["close"].astype(float).to_numpy()
                / frame["close"].astype(float).shift(42).to_numpy()
                - 1.0,
                index=frame["timestamp_ms"].astype("int64").to_numpy(),
            )
        rs_ranks = pd.DataFrame(rs_panel).rank(axis=1, pct=True)
        for symbol, frame in features.items():
            ranks = rs_ranks[symbol].reindex(
                frame["timestamp_ms"].astype("int64")
            ).to_numpy()
            frame["CROSS_SECTIONAL_RS_TOP_THIRD"] = np.where(
                np.isfinite(ranks) & (ranks >= 0.67), 1, 0
            )

        candidate_results = {}
        return_series = {}
        for candidate in expected_candidates:
            metrics = evaluate_stateful(
                features,
                candidate,
                risk_config=risk_config,
                hold_to_test_end=(candidate == "BUY_AND_HOLD_LONG_ONLY"),
                include_return_series=True,
            )
            if (
                not metrics.get("complete_bar_grid")
                or not isinstance(metrics.get("portfolio_return_series"), list)
                or not metrics["portfolio_return_series"]
            ):
                raise ValueError(f"pbo_candidate_oos_grid_unavailable:{market_label}:{candidate}")
            return_series[candidate] = metrics.pop("portfolio_return_series")
            candidate_results[candidate] = metrics

        pbo = compute_pbo_cscv(
            return_series,
            block_count=int(method["block_count"]),
            periods_per_year=float(method["annualization_periods_per_year"]),
            minimum_observations_per_block=int(method["minimum_observations_per_block"]),
        )
        dsr = (
            compute_dsr(
                return_series,
                "ICHIMOKU_MTF_LONG_ONLY",
                expected_candidates,
                dsr_registration,
                periods_per_year=float(method["annualization_periods_per_year"]),
            )
            if dsr_registration is not None
            else {"status": "UNAVAILABLE_NOT_REGISTERED", "dsr_probability": None}
        )
        target_metrics = candidate_results["ICHIMOKU_MTF_LONG_ONLY"]
        target_metrics["pbo_status"] = pbo.get("status", "UNAVAILABLE")
        target_metrics["pbo_value"] = pbo.get("pbo")
        target_metrics["pbo_gate_status"] = pbo.get("gate_status", "UNAVAILABLE")
        target_metrics["dsr_status"] = dsr.get("status", "UNAVAILABLE")
        target_metrics["dsr_value"] = dsr.get("dsr_probability")
        candidate_summary = {
            candidate: {
                key: candidate_results[candidate].get(key)
                for key in (
                    "trade_count", "win_rate", "profit_factor", "mean_net_return",
                    "max_drawdown", "sharpe", "sharpe_status", "complete_bar_grid",
                    "oos_timestamp_count",
                )
            }
            for candidate in expected_candidates
        }
        return {
            "market_type": market_label,
            "provider": dataset["provider"],
            "metrics": target_metrics,
            "pbo_diagnostics": pbo,
            "dsr_diagnostics": dsr,
            "candidate_summary": candidate_summary,
        }

    perpetual = evaluate_market(perpetual_dataset, "PERPETUAL")
    spot = evaluate_market(spot_dataset, "SPOT")

    def gate(market_result: dict) -> dict:
        metrics = market_result["metrics"]
        trade_count = int(metrics.get("trade_count") or 0)
        pf = metrics.get("profit_factor")
        mean_return = metrics.get("mean_net_return")
        max_dd = metrics.get("max_drawdown")
        pbo = market_result["pbo_diagnostics"]
        checks = {
            "minimum_oos_trades": trade_count >= int(acceptance["minimum_oos_trades"]),
            "profit_factor": pf is not None and float(pf) >= float(acceptance["profit_factor_min"]),
            "positive_mean_net_return": (
                mean_return is not None
                and float(mean_return) > float(acceptance["mean_net_return_min_exclusive"])
            ),
            "maximum_drawdown": (
                max_dd is not None
                and abs(float(max_dd)) <= float(acceptance["max_drawdown_abs_max"])
            ),
            "pbo": (
                pbo.get("status") == "COMPUTED"
                and pbo.get("pbo") is not None
                and float(pbo["pbo"]) < float(acceptance["pbo_max"])
            ),
        }
        core_checks = {key: value for key, value in checks.items() if key != "pbo"}
        core_pass = all(core_checks.values())
        full_pass = all(checks.values())
        return {
            "status": (
                "PASS_RESEARCH_ONLY" if full_pass
                else "FAIL_CORE" if not core_pass
                else "FAIL_PBO" if pbo.get("status") == "COMPUTED"
                else "UNAVAILABLE_PBO"
            ),
            "checks": checks,
            "core_metrics_pass": core_pass,
            "pbo_status": pbo.get("status", "UNAVAILABLE"),
            "pbo_value": pbo.get("pbo"),
            "pbo_threshold": float(acceptance["pbo_max"]),
            "research_only": True,
        }

    perp_pf, spot_pf = perpetual["metrics"].get("profit_factor"), spot["metrics"].get("profit_factor")
    perp_mean = perpetual["metrics"].get("mean_net_return")
    spot_mean = spot["metrics"].get("mean_net_return")
    return {
        "classification": "RESEARCH_ONLY",
        "registration_id": registration["registration_id"],
        "pbo_registration_id": pbo_registration["registration_id"],
        "dsr_registration_id": dsr_registration.get("registration_id") if dsr_registration else None,
        "pbo_candidate_universe": pbo_registration["candidate_universe"],
        "source_window": {
            "start_ms": perpetual_dataset["start_ms"],
            "end_ms": perpetual_dataset["end_ms"],
            "same_exact_window": True,
        },
        "perpetual_long_only": perpetual,
        "spot_long_only": spot,
        "performance_gates": {
            "perpetual_long_only": gate(perpetual),
            "spot_long_only": gate(spot),
        },
        "relative_comparison": {
            "spot_minus_perpetual_profit_factor": (
                float(spot_pf) - float(perp_pf)
                if spot_pf is not None and perp_pf is not None else None
            ),
            "spot_minus_perpetual_mean_net_return": (
                float(spot_mean) - float(perp_mean)
                if spot_mean is not None and perp_mean is not None else None
            ),
            "comparison_scope": "SAME_OKX_PROVIDER_DIFFERENT_MARKET_TYPE_LONG_ONLY",
            "independent_provider": False,
        },
        "execution_assumptions": registration["execution"],
        "limitations": [
            "Same venue; this is not independent provider or venue validation.",
            "Spot short positions are excluded; both markets use long-only signals.",
            "The preregistered 0.12% round-trip cost is a fixed proxy, not verified spot fee/slippage.",
            "Perpetual funding is unavailable and not included.",
            "PBO is a retrospective diagnostic over the registered six-strategy 4H long-only family only; it does not cover all prior 1H/short/regime trials.",
            "DSR is a family-local diagnostic over the six registered candidates only; it does not cover all prior research trials. Brier is unavailable until probabilities are calibrated.",
            "Higher-timeframe state is available only after the actual higher-timeframe close.",
        ],
        "promotion_status": "NOT_ELIGIBLE_STAGE2_UNCHANGED",
        "no_strategy_version_increment": True,
    }
