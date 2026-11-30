"""Alternative-market acquisition and matched OKX spot/perpetual RESEARCH_ONLY study."""
from __future__ import annotations

import hashlib
import json
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone
from pathlib import Path

import numpy as np
import pandas as pd

from .data import BAR_MS, fetch_instrument
from .preregistration import UNIVERSE
from .timeframes import resample_complete_bars, add_timeframe_context
from .backtest import evaluate_stateful

SPOT_ARTIFACT_TYPE = "cfss_research_spot_ohlcv_v1"

# هویت دارایی ثابت است؛ شناسهٔ بازار نقدی جدا از قرارداد دائمی نگهداری می‌شود.
SPOT_INSTRUMENTS = {
    canonical: canonical.removesuffix("-SWAP")
    for canonical in UNIVERSE
}


def _canonical_hash(value: dict) -> str:
    payload = json.dumps(
        value, sort_keys=True, separators=(",", ":"), ensure_ascii=False
    ).encode("utf-8")
    return hashlib.sha256(payload).hexdigest()


def fetch_spot_universe(start_ms: int, end_ms: int) -> dict:
    """دریافت OHLCV نقدی واقعی از OKX؛ هیچ داده‌ای از SWAP به SPOT تبدیل نمی‌شود."""
    if start_ms >= end_ms or start_ms % BAR_MS or end_ms % BAR_MS:
        raise ValueError("invalid_spot_time_range")

    def fetch_one(item: tuple[str, str]) -> tuple[str, list[dict], str | None]:
        canonical, spot_inst_id = item
        try:
            rows = fetch_instrument(
                spot_inst_id, start_ms, end_ms, market_type="SPOT"
            )
            return canonical, rows, None
        except Exception as exc:
            return canonical, [], f"{type(exc).__name__}:{str(exc)[:300]}"

    with ThreadPoolExecutor(max_workers=min(8, len(SPOT_INSTRUMENTS))) as executor:
        fetched = list(executor.map(fetch_one, SPOT_INSTRUMENTS.items()))

    instruments = {canonical: rows for canonical, rows, _ in fetched}
    errors = {
        canonical: error
        for canonical, _, error in fetched
        if error is not None
    }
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
        "instrument_mapping": dict(SPOT_INSTRUMENTS),
        "fetch_errors": errors,
        "instruments": instruments,
    }


def spot_quality_report(dataset: dict, now_ms: int | None = None) -> dict:
    """Fail-closed validation of the exact nine-asset spot contract."""
    if (
        dataset.get("classification") != "RESEARCH_ONLY"
        or dataset.get("artifact_type") != SPOT_ARTIFACT_TYPE
        or dataset.get("provider") != "OKX_PUBLIC_SPOT_MARKET_DATA"
        or dataset.get("market_type") != "SPOT"
        or dataset.get("venue") != "OKX"
        or dataset.get("bar") != "1H"
        or dataset.get("instrument_mapping") != SPOT_INSTRUMENTS
    ):
        raise ValueError("spot_dataset_contract_mismatch")

    start_ms = dataset.get("start_ms")
    end_ms = dataset.get("end_ms")
    if (
        not isinstance(start_ms, int)
        or not isinstance(end_ms, int)
        or start_ms >= end_ms
        or start_ms % BAR_MS
        or end_ms % BAR_MS
    ):
        raise ValueError("invalid_spot_dataset_window")

    now_ms = now_ms if now_ms is not None else int(
        datetime.now(timezone.utc).timestamp() * 1000
    )
    instruments = dataset.get("instruments", {})
    actual_symbols = set(instruments)
    expected_symbols = set(UNIVERSE)
    missing = sorted(expected_symbols - actual_symbols)
    unexpected = sorted(actual_symbols - expected_symbols)
    expected_rows = (end_ms - start_ms) // BAR_MS
    results: dict[str, dict] = {}
    all_valid = not missing and not unexpected and not dataset.get("fetch_errors")

    for canonical in UNIVERSE:
        rows = instruments.get(canonical, [])
        timestamps = [int(row["timestamp_ms"]) for row in rows]
        unique_count = len(set(timestamps))
        ordered = timestamps == sorted(timestamps)
        invalid = 0
        wrong_instrument = 0
        for row in rows:
            try:
                o, h, low, close = (
                    float(row["open"]), float(row["high"]),
                    float(row["low"]), float(row["close"]),
                )
                quote_volume = float(row["volume_quote_usdt"])
                valid_ohlc = (
                    0 < low <= min(o, close) <= max(o, close) <= h
                    and quote_volume >= 0
                    and row.get("confirmed") is True
                )
                if not valid_ohlc:
                    invalid += 1
            except (KeyError, TypeError, ValueError):
                invalid += 1
            if row.get("instrument_id") != SPOT_INSTRUMENTS[canonical]:
                wrong_instrument += 1

        aligned = all(
            (timestamp - start_ms) % BAR_MS == 0
            for timestamp in timestamps
        ) if timestamps else False
        coverage = 100.0 * unique_count / expected_rows if expected_rows else 0.0
        latest = max(timestamps) if timestamps else None
        age_hours = (now_ms - latest) / BAR_MS if latest is not None else None
        gaps = sum(
            1 for left, right in zip(sorted(set(timestamps)), sorted(set(timestamps))[1:])
            if right - left != BAR_MS
        )
        ok = (
            bool(rows)
            and unique_count == len(rows)
            and ordered
            and aligned
            and invalid == 0
            and wrong_instrument == 0
            and coverage >= 95.0
            and age_hours is not None
            and -0.01 <= age_hours <= 3.0
        )
        all_valid = all_valid and ok
        results[canonical] = {
            "spot_instrument_id": SPOT_INSTRUMENTS[canonical],
            "rows": len(rows),
            "unique_timestamps": unique_count,
            "ordered": ordered,
            "hourly_grid_aligned": aligned,
            "invalid_ohlc_or_volume_rows": invalid,
            "wrong_instrument_rows": wrong_instrument,
            "hourly_gaps": gaps,
            "expected_rows": expected_rows,
            "coverage_pct": round(coverage, 4),
            "latest_timestamp_ms": latest,
            "latest_age_hours": round(age_hours, 3) if age_hours is not None else None,
            "status": "PASS" if ok else "DEGRADED",
        }

    content_payload = {
        key: dataset[key]
        for key in (
            "provider", "market_type", "venue", "bar",
            "start_ms", "end_ms", "instrument_mapping", "instruments",
        )
    }
    return {
        "classification": "RESEARCH_ONLY",
        "status": "PASS" if all_valid and len(results) == 9 else "DEGRADED",
        "provider": "OKX_PUBLIC_SPOT_MARKET_DATA",
        "market_type": "SPOT",
        "venue": "OKX",
        "expected_instruments": list(UNIVERSE),
        "missing_instruments": missing,
        "unexpected_instruments": unexpected,
        "fetch_errors": dataset.get("fetch_errors", {}),
        "instruments": results,
        "raw_payload_sha256": _canonical_hash(dataset),
        "market_data_sha256": _canonical_hash(content_payload),
        "limitations": [
            "Same OKX venue as the perpetual sample; this is an alternative market, not an independent provider.",
            "Spot OHLCV is not represented as perpetual OHLCV.",
            "No borrowing, shorting, or spot-specific fee schedule is modeled.",
        ],
    }


def save_spot_dataset(dataset: dict, path: str | Path) -> None:
    if dataset.get("artifact_type") != SPOT_ARTIFACT_TYPE:
        raise ValueError("not_a_spot_research_dataset")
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
        raise ValueError("not_a_spot_research_dataset")
    return dataset


def _long_only_features(dataset: dict, constants: dict) -> dict[str, pd.DataFrame]:
    hourly = {
        symbol: pd.DataFrame(rows)
        for symbol, rows in dataset["instruments"].items()
    }
    four_hour = resample_complete_bars(hourly, 1, 4)
    features = add_timeframe_context(
        four_hour, 4, 24, constants=constants
    )
    for frame in features.values():
        frame["long_only_state"] = np.where(
            frame["ichimoku_mtf_state"].astype(float) > 0, 1, 0
        )
    return features


def _acceptance_gate(metrics: dict, acceptance: dict) -> dict:
    trades = int(metrics.get("trade_count") or 0)
    pf = metrics.get("profit_factor")
    mean_return = metrics.get("mean_net_return")
    drawdown = metrics.get("max_drawdown")
    checks = {
        "minimum_oos_trades": trades >= int(acceptance["minimum_oos_trades"]),
        "profit_factor": pf is not None and float(pf) >= float(acceptance["profit_factor_min"]),
        "positive_mean_net_return": (
            mean_return is not None
            and float(mean_return) > float(acceptance["mean_net_return_min_exclusive"])
        ),
        "maximum_drawdown": (
            drawdown is not None
            and abs(float(drawdown)) <= float(acceptance["max_drawdown_abs_max"])
        ),
    }
    core_pass = all(checks.values())
    pbo_status = metrics.get("pbo_status", "UNAVAILABLE_NOT_COMPUTED")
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
        "thresholds": acceptance,
    }


def evaluate_spot_alternative(
    perpetual_dataset: dict, spot_dataset: dict, registration: dict
) -> dict:
    """Matched long-only 4H MTF replay; same venue and same cost proxy are explicit."""
    if registration.get("registration_id") != "innovation-alternative-market-v1":
        raise ValueError("invalid_alternative_market_registration")
    if (
        perpetual_dataset.get("start_ms") != spot_dataset.get("start_ms")
        or perpetual_dataset.get("end_ms") != spot_dataset.get("end_ms")
    ):
        raise ValueError("spot_perpetual_window_mismatch")
    if (
        perpetual_dataset.get("provider") != "OKX_PUBLIC_MARKET_DATA"
        or spot_dataset.get("provider") != "OKX_PUBLIC_SPOT_MARKET_DATA"
        or spot_dataset.get("market_type") != "SPOT"
        or set(perpetual_dataset.get("instruments", {})) != set(UNIVERSE)
        or set(spot_dataset.get("instruments", {})) != set(UNIVERSE)
    ):
        raise ValueError("alternative_market_source_contract_mismatch")

    reference = registration["source_dataset"]
    if (
        perpetual_dataset["start_ms"] != reference["start_ms"]
        or perpetual_dataset["end_ms"] != reference["end_ms"]
    ):
        raise ValueError("perpetual_window_not_preregistered")
    constants = registration["fixed_indicator_constants"]
    risk = {
        "stop_atr_multiple": float(constants["stop_atr_multiple"]),
        "target_atr_multiple": float(constants["target_atr_multiple"]),
    }
    spot_features = _long_only_features(spot_dataset, constants)
    perpetual_features = _long_only_features(perpetual_dataset, constants)
    spot_metrics = evaluate_stateful(
        spot_features, "long_only_state", risk_config=risk
    )
    perpetual_metrics = evaluate_stateful(
        perpetual_features, "long_only_state", risk_config=risk
    )
    acceptance = registration["validation"]["acceptance"]
    return {
        "classification": "RESEARCH_ONLY",
        "registration_id": registration["registration_id"],
        "hypothesis": registration["hypothesis"],
        "timeframe": registration["timeframe"],
        "execution_assumptions": registration["execution"],
        "strategies": {
            "spot_long_only": spot_metrics,
            "perpetual_long_only": perpetual_metrics,
        },
        "performance_gates": {
            "spot_long_only": _acceptance_gate(spot_metrics, acceptance),
            "perpetual_long_only": _acceptance_gate(perpetual_metrics, acceptance),
        },
        "market_comparison": {
            "same_venue": True,
            "venue": "OKX",
            "spot_market_type": "SPOT",
            "perpetual_market_type": "SWAP",
            "independent_provider": False,
            "same_rules_and_fixed_parameters": True,
            "same_cost_proxy_pct_round_trip": 0.12,
            "spot_specific_fees_verified": False,
            "perpetual_funding_included": False,
        },
        "promotion_status": "NOT_ELIGIBLE_STAGE2_UNCHANGED",
        "limitations": list(registration.get("limitations", [])) + [
            "The same 0.12% cost proxy is applied to both market types; actual spot fees are not verified.",
            "This experiment cannot establish cross-provider independence or production market-reference coverage.",
        ],
    }
