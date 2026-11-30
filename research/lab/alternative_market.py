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
) -> dict:
    """Evaluate the fixed 4H Ichimoku rule long-only on spot and perpetual."""
    from .backtest import evaluate_stateful
    from .timeframes import add_timeframe_context, resample_complete_bars

    if registration.get("registration_id") != "innovation-alternative-market-v1":
        raise ValueError("invalid_alternative_market_registration")
    if spot_dataset.get("market_type") != "SPOT":
        raise ValueError("alternative_market_requires_spot_dataset")
    if (
        perpetual_dataset.get("start_ms") != spot_dataset.get("start_ms")
        or perpetual_dataset.get("end_ms") != spot_dataset.get("end_ms")
    ):
        raise ValueError("spot_perpetual_window_mismatch")
    reference = registration.get("source_dataset", {})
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
    ):
        raise ValueError("alternative_market_source_contract_mismatch")
    if set(perpetual_dataset.get("instruments", {})) != set(UNIVERSE):
        raise ValueError("perpetual_universe_mismatch")
    if set(spot_dataset.get("instruments", {})) != set(UNIVERSE):
        raise ValueError("spot_universe_mismatch")

    constants = registration["fixed_indicator_constants"]
    acceptance = registration["validation"]["acceptance"]
    risk_config = {
        "stop_atr_multiple": float(constants["stop_atr_multiple"]),
        "target_atr_multiple": float(constants["target_atr_multiple"]),
    }

    def evaluate_market(dataset: dict, market_label: str) -> dict:
        frames = {
            symbol: pd.DataFrame(rows)
            for symbol, rows in dataset["instruments"].items()
        }
        four_hour = resample_complete_bars(frames, 1, 4)
        features = add_timeframe_context(four_hour, 4, 24, constants)
        # Spot shorting/borrow is excluded. Perpetual is restricted to
        # long-only too, so direction exposure is comparable.
        for frame in features.values():
            frame["long_only_state"] = np.where(
                frame["ichimoku_mtf_state"].astype(float) > 0.0, 1, 0
            )
        metrics = evaluate_stateful(
            features, "long_only_state", risk_config=risk_config
        )
        return {
            "market_type": market_label,
            "provider": dataset["provider"],
            "metrics": metrics,
        }

    perpetual = evaluate_market(perpetual_dataset, "PERPETUAL")
    spot = evaluate_market(spot_dataset, "SPOT")

    def gate(metrics: dict) -> dict:
        trade_count = int(metrics.get("trade_count") or 0)
        pf = metrics.get("profit_factor")
        mean_return = metrics.get("mean_net_return")
        max_dd = metrics.get("max_drawdown")
        pbo_status = metrics.get("pbo_status", "UNAVAILABLE_NOT_COMPUTED")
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
        }
        core_pass = all(checks.values())
        return {
            "status": (
                "PASS" if core_pass and pbo_status == "PASS"
                else "FAIL_CORE" if not core_pass
                else "UNAVAILABLE_PBO"
            ),
            "core_checks": checks,
            "core_metrics_pass": core_pass,
            "pbo_status": pbo_status,
            "pbo_required": True,
        }

    perp_gate = gate(perpetual["metrics"])
    spot_gate = gate(spot["metrics"])
    perp_pf, spot_pf = perpetual["metrics"].get("profit_factor"), spot["metrics"].get("profit_factor")
    perp_mean = perpetual["metrics"].get("mean_net_return")
    spot_mean = spot["metrics"].get("mean_net_return")
    return {
        "classification": "RESEARCH_ONLY",
        "registration_id": registration["registration_id"],
        "source_window": {
            "start_ms": perpetual_dataset["start_ms"],
            "end_ms": perpetual_dataset["end_ms"],
            "same_exact_window": True,
        },
        "perpetual_long_only": perpetual,
        "spot_long_only": spot,
        "performance_gates": {
            "perpetual_long_only": perp_gate,
            "spot_long_only": spot_gate,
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
            "DSR, PBO and Brier are unavailable; the full acceptance gate cannot pass by omission.",
            "Higher-timeframe state is available only after the actual higher-timeframe close.",
        ],
        "promotion_status": "NOT_ELIGIBLE_STAGE2_UNCHANGED",
        "no_strategy_version_increment": True,
    }
