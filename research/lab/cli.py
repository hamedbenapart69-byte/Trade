"""CLI for immutable preregistration, OKX data acquisition, quality and research runs."""
from __future__ import annotations

import argparse
import json
from datetime import datetime, timezone
from pathlib import Path

import pandas as pd

from .preregistration import create_registration, load_registration, load_alternative_market_registration, UNIVERSE
from .data import fetch_universe, quality_report, save_dataset, load_dataset
from .alternative_market import fetch_spot_universe, SPOT_INSTRUMENTS
from .signals import add_context
from .backtest import evaluate, evaluate_stateful
from .derivatives import fetch_derivatives_universe, derivatives_quality_report, save_derivatives_dataset
from .timeframes import resample_complete_bars, add_timeframe_context
from .alternative_market import (
    fetch_spot_universe, spot_quality_report, save_spot_dataset,
    load_spot_dataset, evaluate_spot_alternative,
)


def _dataset_comparison(dataset: dict, quality: dict, reference: dict | None) -> dict:
    if not reference:
        return {"dataset_comparison_status": "NOT_REQUIRED"}
    reference_complete = (
        isinstance(reference.get("start_ms"), int)
        and isinstance(reference.get("end_ms"), int)
        and reference.get("start_ms", 0) > 0
        and reference.get("end_ms", 0) > reference.get("start_ms", 0)
        and isinstance(reference.get("market_data_sha256"), str)
        and len(reference.get("market_data_sha256", "")) == 64
    )
    range_matches = reference_complete and (
        dataset.get("start_ms") == reference["start_ms"]
        and dataset.get("end_ms") == reference["end_ms"]
    )
    hash_matches = reference_complete and (
        quality.get("market_data_sha256") == reference["market_data_sha256"]
    )
    return {
        "dataset_comparison_status": (
            "PASS_EXACT_REFERENCE" if reference_complete and range_matches and hash_matches
            else "FAIL_REFERENCE_DATA_MISMATCH"
        ),
        "reference_complete": reference_complete,
        "matches_v1_reference_range": range_matches,
        "matches_v1_reference_market_data": hash_matches,
        "v1_reference_market_data_sha256": reference.get("market_data_sha256"),
    }


def _performance_gates(registration: dict, strategies: dict) -> dict:
    """Fail closed when core metrics fail or PBO remains unavailable."""
    validation = registration.get("validation", {})
    gate = validation.get("performance_gate", {})
    minimum_trades = int(validation.get("minimum_trade_count_for_performance_gate", 100))
    minimum_pf = float(gate.get("profit_factor_min", 1.2))
    maximum_dd = float(gate.get("max_drawdown_max", 0.25))
    results = {}
    for name, metrics in strategies.items():
        trades = int(metrics.get("trade_count") or 0)
        pf = metrics.get("profit_factor")
        mean_return = metrics.get("mean_net_return")
        drawdown = metrics.get("max_drawdown")
        core_checks = {
            "minimum_trade_count": trades >= minimum_trades,
            "profit_factor": pf is not None and float(pf) >= minimum_pf,
            "positive_mean_net_return": mean_return is not None and float(mean_return) > 0.0,
            "maximum_drawdown": drawdown is not None and abs(float(drawdown)) <= maximum_dd,
        }
        core_pass = all(core_checks.values())
        pbo_status = metrics.get("pbo_status", "UNAVAILABLE_NOT_COMPUTED")
        full_pass = core_pass and pbo_status == "PASS"
        results[name] = {
            "status": "PASS" if full_pass else ("FAIL_CORE" if not core_pass else "UNAVAILABLE_PBO"),
            "core_checks": core_checks,
            "core_metrics_pass": core_pass,
            "pbo_status": pbo_status,
            "pbo_required": True,
            "thresholds": {
                "minimum_oos_trades": minimum_trades,
                "profit_factor_min": minimum_pf,
                "max_drawdown_abs_max": maximum_dd,
            },
        }

    if registration.get("registration_id") == "ichimoku-mtf-v3-btc-regime":
        v3 = strategies.get("ICHIMOKU_MTF_BTC_REGIME_RESTRICTED", {})
        v2 = strategies.get("ICHIMOKU_MTF_STATEFUL_V2_REFERENCE", {})
        v3_pf, v2_pf = v3.get("profit_factor"), v2.get("profit_factor")
        v3_mean = v3.get("mean_net_return")
        comparative_core = {
            "v3_pf_exceeds_v2": v3_pf is not None and v2_pf is not None and float(v3_pf) > float(v2_pf),
            "v3_mean_net_return_positive": v3_mean is not None and float(v3_mean) > 0.0,
            "v3_minimum_trade_count": int(v3.get("trade_count") or 0) >= minimum_trades,
            "v3_maximum_drawdown": v3.get("max_drawdown") is not None and abs(float(v3["max_drawdown"])) <= maximum_dd,
        }
        core_pass = all(comparative_core.values())
        pbo_status = v3.get("pbo_status", "UNAVAILABLE_NOT_COMPUTED")
        results["V3_VS_V2_COMPARATIVE_GATE"] = {
            "status": "PASS" if core_pass and pbo_status == "PASS" else ("FAIL_CORE" if not core_pass else "UNAVAILABLE_PBO"),
            "core_checks": comparative_core,
            "core_metrics_pass": core_pass,
            "pbo_status": pbo_status,
            "pbo_required": True,
        }
    return results


def _summary(report: dict) -> dict:
    return {
        "classification": report.get("classification"),
        "registration_id": report.get("registration_id"),
        "registration_sha256": report.get("registration_sha256"),
        "dataset_quality": report.get("dataset_quality", {}).get("status"),
        "promotion_status": report.get("promotion_status"),
        "dataset_comparison_status": report.get("dataset_comparison_status"),
        "performance_gates": report.get("performance_gates"),
        "strategies": {
            name: {
                key: metrics.get(key)
                for key in [
                    "status",
                    "trade_count",
                    "win_rate",
                    "profit_factor",
                    "mean_net_return",
                    "max_drawdown",
                    "sharpe",
                    "sharpe_status",
                    "dsr_status",
                    "pbo_status",
                ]
            }
            for name, metrics in report.get("strategies", {}).items()
        },
    }


def main() -> int:
    parser = argparse.ArgumentParser(
        description="CFSS RESEARCH_ONLY lab; no production signal promotion"
    )
    sub = parser.add_subparsers(dest="command", required=True)

    prereg = sub.add_parser("preregister")
    prereg.add_argument("--version", choices=["v1", "v2", "v3"], default="v1")
    prereg.add_argument("--output", default=None)

    fetch = sub.add_parser("fetch")
    fetch.add_argument("--days", type=int, default=730)
    fetch.add_argument("--start-ms", type=int, default=None)
    fetch.add_argument("--end-ms", type=int, default=None)
    fetch.add_argument("--output", default="research/data/okx-nine-asset-1h.json")

    spot_fetch = sub.add_parser("fetch-spot")
    spot_fetch.add_argument("--start-ms", type=int, required=True)
    spot_fetch.add_argument("--end-ms", type=int, required=True)
    spot_fetch.add_argument("--output", default="research/data/okx-nine-asset-spot-1h.json")

    alternative_run = sub.add_parser("run-alternative-market")
    alternative_run.add_argument("--perp-data", default="research/reference-v1/data/okx-nine-asset-1h.json")
    alternative_run.add_argument("--spot-data", default="research/data/okx-nine-asset-spot-1h.json")
    alternative_run.add_argument("--registration", default="research/evidence/innovation-alternative-market-v1.json")
    alternative_run.add_argument("--output", default="research/evidence/innovation-alternative-market-v1-report.json")

    derivatives = sub.add_parser("fetch-derivatives")
    derivatives.add_argument("--days", type=int, default=30)
    derivatives.add_argument("--output", default="research/data/okx-nine-asset-derivatives-30d.json")

    spot_fetch = sub.add_parser("fetch-spot")
    spot_fetch.add_argument("--start-ms", type=int, required=True)
    spot_fetch.add_argument("--end-ms", type=int, required=True)
    spot_fetch.add_argument("--output", default="research/data/okx-nine-asset-spot-1h.json")

    alternative_run = sub.add_parser("run-alternative-market")
    alternative_run.add_argument("--perp-data", default="research/data/okx-nine-asset-1h.json")
    alternative_run.add_argument("--spot-data", default="research/data/okx-nine-asset-spot-1h.json")
    alternative_run.add_argument("--registration", default="research/evidence/innovation-alternative-market-v1.json")
    alternative_run.add_argument("--output", default="research/evidence/innovation-alternative-market-v1-report.json")

    timeframe_run = sub.add_parser("run-timeframe-shift")
    timeframe_run.add_argument("--data", default="research/data/okx-nine-asset-1h.json")
    timeframe_run.add_argument("--registration", default="research/evidence/innovation-timeframe-shift-v1.json")
    timeframe_run.add_argument("--output", default="research/evidence/innovation-timeframe-shift-v1-report.json")

    run = sub.add_parser("run")
    run.add_argument("--data", default="research/data/okx-nine-asset-1h.json")
    run.add_argument(
        "--registration",
        default="research/evidence/preregistration-ichimoku-v1.json",
    )
    run.add_argument("--output", default=None)

    args = parser.parse_args()

    if args.command == "preregister":
        output = args.output or (
            f"research/evidence/preregistration-ichimoku-{args.version}.json"
        )
        registration = create_registration(output, args.version)
        print(
            json.dumps(
                {
                    "status": "REGISTERED",
                    "classification": "RESEARCH_ONLY",
                    "registration_id": registration["registration_id"],
                    "spec_sha256": registration["spec_sha256"],
                    "output": output,
                }
            )
        )
        return 0

    if args.command == "fetch":
        if (args.start_ms is None) != (args.end_ms is None):
            raise SystemExit("both_start_ms_and_end_ms_are_required")
        if args.start_ms is not None:
            start, end = args.start_ms, args.end_ms
            if start >= end or start % 3_600_000 or end % 3_600_000:
                raise SystemExit("invalid_hour_aligned_start_end_range")
        else:
            now_ms = int(datetime.now(timezone.utc).timestamp() * 1000)
            end = (now_ms // 3_600_000) * 3_600_000
            start = end - args.days * 24 * 60 * 60 * 1000
        dataset = fetch_universe(start, end, UNIVERSE)
        # Fixed historical comparison windows are validated as-of their own
        # exclusive end boundary; current freshness belongs to live pipelines.
        quality_as_of_ms = dataset["end_ms"] if args.start_ms is not None else None
        quality = quality_report(dataset, now_ms=quality_as_of_ms)
        save_dataset(dataset, args.output)
        print(
            json.dumps(
                {"data_path": args.output, "quality": quality},
                indent=2,
            )
        )
        return 0 if quality["status"] == "PASS" else 2

    if args.command == "fetch-spot":
        if args.start_ms >= args.end_ms or args.start_ms % 3_600_000 or args.end_ms % 3_600_000:
            raise SystemExit("invalid_hour_aligned_spot_range")
        dataset = fetch_spot_universe(args.start_ms, args.end_ms)
        quality = quality_report(dataset, now_ms=dataset["end_ms"])
        save_dataset(dataset, args.output)
        print(json.dumps({"data_path": args.output, "quality": quality}, indent=2, allow_nan=False))
        return 0 if quality["status"] == "PASS" else 2

    if args.command == "run-alternative-market":
        registration = load_alternative_market_registration(args.registration)
        perp_dataset = load_dataset(args.perp_data)
        spot_dataset = load_dataset(args.spot_data)
        source = registration["source_dataset"]
        expected_start, expected_end = source["start_ms"], source["end_ms"]
        perp_quality = quality_report(perp_dataset, now_ms=perp_dataset["end_ms"])
        spot_quality = quality_report(spot_dataset, now_ms=spot_dataset["end_ms"])
        perp_hash_matches = perp_quality["market_data_sha256"] == source["perpetual_market_data_sha256"]
        exact_window = (
            perp_dataset["start_ms"] == expected_start == spot_dataset["start_ms"]
            and perp_dataset["end_ms"] == expected_end == spot_dataset["end_ms"]
        )
        spot_mapping_matches = spot_dataset.get("instrument_mapping") == SPOT_INSTRUMENTS
        spot_scope_valid = (
            spot_dataset.get("provider") == source["spot_provider"]
            and spot_dataset.get("market_type") == "SPOT"
            and spot_dataset.get("venue") == "OKX"
        )
        perp_scope_valid = (
            perp_dataset.get("provider") == source["perpetual_provider"]
            and all(
                str(rows[0].get("instrument_id", "")).endswith("-SWAP")
                for rows in perp_dataset.get("instruments", {}).values() if rows
            )
        )
        data_status = (
            "PASS" if perp_quality["status"] == "PASS" and spot_quality["status"] == "PASS"
            and perp_hash_matches and exact_window and spot_mapping_matches and spot_scope_valid and perp_scope_valid
            else "FAIL_DATA_OR_SCOPE"
        )
        if data_status != "PASS":
            report = {
                "classification": "RESEARCH_ONLY",
                "registration_id": registration["registration_id"],
                "registration_sha256": registration["registration_sha256"],
                "data_status": data_status,
                "perpetual_quality": perp_quality,
                "spot_quality": spot_quality,
                "perpetual_reference_hash_matches": perp_hash_matches,
                "exact_window_matches": exact_window,
                "spot_mapping_matches": spot_mapping_matches,
                "spot_scope_valid": spot_scope_valid,
                "perpetual_scope_valid": perp_scope_valid,
                "promotion_status": "NOT_ELIGIBLE_STAGE2_OR_FUTURES_PRODUCTION",
            }
            out = Path(args.output); out.parent.mkdir(parents=True, exist_ok=True)
            out.write_text(json.dumps(report, indent=2, allow_nan=False) + "\\n", encoding="utf-8")
            print(json.dumps(report, indent=2, allow_nan=False))
            return 2

        constants = registration["fixed_indicator_constants"]
        risk_config = {
            "stop_atr_multiple": constants["stop_atr_multiple"],
            "target_atr_multiple": constants["target_atr_multiple"],
        }
        def evaluate_market(dataset: dict, market_label: str) -> dict:
            frames = {symbol: pd.DataFrame(rows) for symbol, rows in dataset["instruments"].items()}
            base_frames = resample_complete_bars(frames, 1, 4)
            features = add_timeframe_context(base_frames, 4, 24, constants)
            for frame in features.values():
                frame["ichimoku_mtf_state_long_only"] = (pd.to_numeric(frame["ichimoku_mtf_state"], errors="coerce").fillna(0) > 0).astype(int)
            metrics = evaluate_stateful(
                features, "ichimoku_mtf_state_long_only", risk_config=risk_config
            )
            metrics["market_type"] = market_label
            metrics["funding_status"] = "NOT_APPLICABLE_SPOT" if market_label == "SPOT" else "UNAVAILABLE_NOT_INCLUDED"
            resampling = {}
            for symbol, frame in base_frames.items():
                ts = frame.timestamp_ms.astype("int64").to_numpy()
                diffs = pd.Series(ts).diff().dropna()
                resampling[symbol] = {
                    "bars": int(len(frame)),
                    "duplicate_timestamps": int(frame.timestamp_ms.duplicated().sum()),
                    "gaps": int((diffs != 4 * 3_600_000).sum()),
                    "status": "PASS" if len(frame) > 0 and not frame.timestamp_ms.duplicated().any() and (diffs == 4 * 3_600_000).all() else "DEGRADED",
                }
            return {"metrics": metrics, "resampling_quality": resampling}

        perp_result = evaluate_market(perp_dataset, "USDT_PERPETUAL")
        spot_result = evaluate_market(spot_dataset, "SPOT")
        acceptance = registration["validation"]["acceptance"]
        def gate(metrics: dict) -> dict:
            checks = {
                "minimum_oos_trades": int(metrics.get("trade_count") or 0) >= acceptance["minimum_oos_trades"],
                "profit_factor": metrics.get("profit_factor") is not None and float(metrics["profit_factor"]) >= acceptance["profit_factor_min"],
                "positive_mean_net_return": metrics.get("mean_net_return") is not None and float(metrics["mean_net_return"]) > acceptance["mean_net_return_min_exclusive"],
                "maximum_drawdown": metrics.get("max_drawdown") is not None and abs(float(metrics["max_drawdown"])) <= acceptance["max_drawdown_abs_max"],
            }
            core_pass = all(checks.values())
            pbo_status = metrics.get("pbo_status", "UNAVAILABLE_NOT_COMPUTED")
            return {
                "status": "PASS" if core_pass and pbo_status == "PASS" else ("FAIL_CORE" if not core_pass else "UNAVAILABLE_PBO"),
                "core_checks": checks,
                "core_metrics_pass": core_pass,
                "pbo_status": pbo_status,
                "pbo_required": True,
            }
        spot_metrics, perp_metrics = spot_result["metrics"], perp_result["metrics"]
        comparative = {
            "spot_vs_perpetual_profit_factor_delta": (
                float(spot_metrics["profit_factor"]) - float(perp_metrics["profit_factor"])
                if spot_metrics.get("profit_factor") is not None and perp_metrics.get("profit_factor") is not None else None
            ),
            "spot_vs_perpetual_mean_net_return_delta": (
                float(spot_metrics["mean_net_return"]) - float(perp_metrics["mean_net_return"])
                if spot_metrics.get("mean_net_return") is not None and perp_metrics.get("mean_net_return") is not None else None
            ),
            "H2_status": "DESCRIPTIVE_ONLY_NO_NUMERIC_MATERIALITY_THRESHOLD_PREREGISTERED",
            "venue_independence": False,
            "market_type_separation": "SPOT_AND_USDT_PERPETUAL_REPORTED_SEPARATELY",
        }
        report = {
            "classification": "RESEARCH_ONLY",
            "registration_id": registration["registration_id"],
            "registration_sha256": registration["registration_sha256"],
            "data_status": data_status,
            "perpetual_dataset_quality": perp_quality,
            "spot_dataset_quality": spot_quality,
            "perpetual_reference_hash_matches": perp_hash_matches,
            "spot_market_data_sha256": spot_quality["market_data_sha256"],
            "perpetual_market_data_sha256": perp_quality["market_data_sha256"],
            "time_window": {"start_ms": expected_start, "end_ms": expected_end},
            "strategies": {
                "OKX_SPOT_4H_MTF_1D_LONG_ONLY": spot_metrics,
                "OKX_PERPETUAL_4H_MTF_1D_LONG_ONLY": perp_metrics,
            },
            "resampling_quality": {
                "spot": spot_result["resampling_quality"],
                "perpetual": perp_result["resampling_quality"],
            },
            "performance_gates": {
                "spot": gate(spot_metrics),
                "perpetual_reference": gate(perp_metrics),
            },
            "comparative_analysis": comparative,
            "promotion_status": "NOT_ELIGIBLE_STAGE2_OR_FUTURES_PRODUCTION",
            "limitations": registration["limitations"],
            "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        }
        out = Path(args.output); out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(json.dumps(report, indent=2, allow_nan=False) + "\\n", encoding="utf-8")
        print(json.dumps(_summary(report), indent=2, allow_nan=False))
        return 0

    if args.command == "fetch-derivatives":
        if args.days < 1 or args.days > 31:
            raise SystemExit("derivatives_days_must_be_1_to_31")
        now_ms = int(datetime.now(timezone.utc).timestamp() * 1000)
        end = (now_ms // 3_600_000) * 3_600_000
        start = end - args.days * 24 * 60 * 60 * 1000
        dataset = fetch_derivatives_universe(start, end)
        quality = derivatives_quality_report(dataset)
        save_derivatives_dataset(dataset, args.output)
        print(json.dumps({"data_path": args.output, "quality": quality}, indent=2, allow_nan=False))
        return 0 if quality["status"] == "PASS" else 2

    if args.command == "fetch-spot":
        if args.start_ms >= args.end_ms or args.start_ms % 3_600_000 or args.end_ms % 3_600_000:
            raise SystemExit("invalid_hour_aligned_spot_time_range")
        dataset = fetch_spot_universe(args.start_ms, args.end_ms)
        quality = spot_quality_report(dataset, now_ms=dataset["end_ms"])
        save_spot_dataset(dataset, args.output)
        print(json.dumps({"data_path": args.output, "quality": quality}, indent=2, allow_nan=False))
        return 0 if quality["status"] == "PASS" else 2

    if args.command == "run-alternative-market":
        registration_path = Path(args.registration)
        registration = json.loads(registration_path.read_text(encoding="utf-8"))
        if registration.get("registration_id") != "innovation-alternative-market-v1":
            raise SystemExit("invalid_alternative_market_registration")
        perpetual_dataset = load_dataset(args.perp_data)
        spot_dataset = load_spot_dataset(args.spot_data)
        perp_quality = quality_report(perpetual_dataset, now_ms=perpetual_dataset["end_ms"])
        # The spot artifact is a deliberately frozen historical window.
        # Validate candle freshness as-of its exclusive data boundary, matching
        # the perpetual comparison, rather than against the later retrieval clock.
        spot_quality = spot_quality_report(
            spot_dataset,
            now_ms=spot_dataset["end_ms"],
        )
        if perp_quality["status"] != "PASS" or spot_quality["status"] != "PASS":
            raise SystemExit("alternative_market_source_data_quality_failed")
        reference = registration["comparison_reference_dataset"]
        perp_comparison = _dataset_comparison(perpetual_dataset, perp_quality, reference)
        if perp_comparison["dataset_comparison_status"] != "PASS_EXACT_REFERENCE":
            raise SystemExit("alternative_market_perpetual_reference_mismatch")
        if (
            spot_dataset["start_ms"] != registration["comparison_reference_dataset"]["start_ms"]
            or spot_dataset["end_ms"] != registration["comparison_reference_dataset"]["end_ms"]
        ):
            raise SystemExit("alternative_market_spot_window_mismatch")
        report = evaluate_spot_alternative(perpetual_dataset, spot_dataset, registration)
        report.update({
            "registration_sha256": __import__("hashlib").sha256(
                registration_path.read_bytes()
            ).hexdigest(),
            "perpetual_dataset_quality": perp_quality,
            "spot_dataset_quality": spot_quality,
            "perpetual_dataset_comparison": perp_comparison,
            "dataset_locks": {
                "perpetual_market_data_sha256": perp_quality["market_data_sha256"],
                "spot_market_data_sha256": spot_quality["market_data_sha256"],
                "spot_hash_locked_after_quality_before_evaluation": True,
                "spot_raw_payload_sha256": spot_quality["raw_payload_sha256"],
            },
            "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        })
        output = Path(args.output)
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(json.dumps(report, indent=2, allow_nan=False) + "\n", encoding="utf-8")
        print(json.dumps({
            "classification": report["classification"],
            "registration_id": report["registration_id"],
            "perpetual_quality": perp_quality["status"],
            "spot_quality": spot_quality["status"],
            "perpetual_gate": report["performance_gates"]["perpetual_long_only"]["status"],
            "spot_gate": report["performance_gates"]["spot_long_only"]["status"],
            "promotion_status": report["promotion_status"],
            "independent_provider": False,
        }, indent=2, allow_nan=False))
        return 0

    if args.command == "run-timeframe-shift":
        registration_path = Path(args.registration)
        registration = json.loads(registration_path.read_text(encoding="utf-8"))
        if registration.get("registration_id") != "innovation-timeframe-shift-v1":
            raise SystemExit("invalid_timeframe_shift_registration")
        dataset = load_dataset(args.data)
        # A frozen, hash-locked historical dataset is validated as-of its original
        # retrieval timestamp; current age must not invalidate reproducible research.
        retrieved_at = datetime.fromisoformat(dataset["retrieved_at_utc"].replace("Z", "+00:00"))
        quality = quality_report(
            dataset,
            now_ms=int(retrieved_at.astimezone(timezone.utc).timestamp() * 1000),
        )
        if quality["status"] != "PASS":
            print(json.dumps({"dataset_quality": quality}, indent=2, allow_nan=False))
            raise SystemExit("research_data_quality_gate_failed_at_source_retrieval_time")
        reference = registration["comparison_reference_dataset"]
        comparison = _dataset_comparison(dataset, quality, reference)
        if comparison["dataset_comparison_status"] != "PASS_EXACT_REFERENCE":
            raise SystemExit("timeframe_shift_dataset_reference_mismatch")
        frames = {symbol: pd.DataFrame(rows) for symbol, rows in dataset["instruments"].items()}
        constants = registration["fixed_indicator_constants"]
        risk_config = {
            "stop_atr_multiple": constants["stop_atr_multiple"],
            "target_atr_multiple": constants["target_atr_multiple"],
        }
        baseline_features = add_context(frames, registration["tunable_parameters"], constants)
        baseline = evaluate_stateful(baseline_features, "ichimoku_mtf_state", risk_config=risk_config)
        strategies = {"ICHIMOKU_1H_V2_REFERENCE": baseline}
        resampling_quality = {}
        for label, base_hours, higher_hours in (
            ("4H", 4, 24),
            ("1D", 24, 168),
        ):
            base_frames = resample_complete_bars(frames, 1, base_hours)
            features = add_timeframe_context(base_frames, base_hours, higher_hours, constants)
            result = evaluate_stateful(features, "ichimoku_mtf_state", risk_config=risk_config)
            strategies[f"ICHIMOKU_{label}_MTF"] = result
            per_asset = {}
            for symbol, frame in base_frames.items():
                ts = frame.timestamp_ms.astype("int64").to_numpy()
                diffs = pd.Series(ts).diff().dropna()
                per_asset[symbol] = {
                    "bars": int(len(frame)),
                    "interval_ms": int(diffs.mode().iloc[0]) if len(diffs) else None,
                    "duplicate_timestamps": int(frame.timestamp_ms.duplicated().sum()),
                    "gaps": int((diffs != base_hours * 3_600_000).sum()),
                    "status": "PASS" if len(frame) > 0 and not frame.timestamp_ms.duplicated().any() and (diffs == base_hours * 3_600_000).all() else "DEGRADED",
                }
            resampling_quality[label] = per_asset
        gates = {}
        for name, metrics in strategies.items():
            pbo_available = metrics.get("pbo_status") not in (None, "UNAVAILABLE_NOT_COMPUTED")
            pf = metrics.get("profit_factor")
            mean_return = metrics.get("mean_net_return")
            max_dd = metrics.get("max_drawdown")
            trade_count = int(metrics.get("trade_count") or 0)
            core_pass = (
                trade_count >= registration["validation"]["acceptance"]["minimum_oos_trades"] and
                pf is not None and pf >= registration["validation"]["acceptance"]["profit_factor_min"] and
                mean_return is not None and mean_return > 0 and
                max_dd is not None and abs(max_dd) <= registration["validation"]["acceptance"]["max_drawdown_abs_max"]
            )
            gates[name] = {
                "core_metrics_pass": core_pass,
                "pbo_available": pbo_available,
                "status": "PASS" if core_pass and pbo_available and metrics.get("pbo_status") == "PASS" else "FAIL" if not core_pass else "UNAVAILABLE_PBO",
            }
        report = {
            "classification": "RESEARCH_ONLY",
            "registration_id": registration["registration_id"],
            "registration_sha256": __import__("hashlib").sha256(registration_path.read_bytes()).hexdigest(),
            "source_dataset_quality": quality,
            "source_dataset_retrieved_at_utc": dataset["retrieved_at_utc"],
            "quality_evaluated_as_of_retrieval_time": True,
            "dataset_comparison": comparison,
            "timeframe_resampling_quality": resampling_quality,
            "strategies": strategies,
            "performance_gates": gates,
            "generated_at_utc": datetime.now(timezone.utc).isoformat(),
            "promotion_status": "NOT_ELIGIBLE_STAGE2_UNCHANGED",
            "no_strategy_version_increment": True,
        }
        out = Path(args.output)
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(json.dumps(report, indent=2, allow_nan=False) + "\n", encoding="utf-8")
        print(json.dumps(_summary(report), indent=2, allow_nan=False))
        return 0

    registration = load_registration(args.registration)
    dataset = load_dataset(args.data)
    # Research artifacts may intentionally replay a fixed historical window.
    # Validate candle freshness relative to that window, not wall-clock now.
    quality = quality_report(dataset, now_ms=dataset["end_ms"])
    if quality["status"] != "PASS":
        raise SystemExit("research_data_quality_gate_failed")

    dataset_lock = {
        "raw_payload_sha256": quality["raw_payload_sha256"],
        "market_data_sha256": quality["market_data_sha256"],
        "start_ms": dataset["start_ms"],
        "end_ms": dataset["end_ms"],
        "locked_after_fetch_before_strategy_evaluation": True,
    }
    comparison_reference = registration.get("comparison_reference_dataset")
    comparison = _dataset_comparison(dataset, quality, comparison_reference)
    dataset_lock.update({
        key: value for key, value in comparison.items()
        if key != "dataset_comparison_status"
    })
    if comparison["dataset_comparison_status"] == "FAIL_REFERENCE_DATA_MISMATCH":
        output = args.output or (
            "research/evidence/ichimoku-v2-report.json"
            if registration["registration_id"] == "ichimoku-mtf-v2-stateful"
            else "research/evidence/ichimoku-v1-report.json"
        )
        report = {
            "classification": "RESEARCH_ONLY",
            "registration_id": registration["registration_id"],
            "registration_sha256": registration["spec_sha256"],
            "dataset_quality": quality,
            "dataset_lock": dataset_lock,
            "dataset_comparison_status": comparison["dataset_comparison_status"],
            "strategies": {},
            "promotion_status": "NOT_ELIGIBLE_STAGE2_UNCHANGED",
            "termination_reason": "exact_v1_comparison_dataset_not_reproduced",
        }
        out = Path(output)
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(json.dumps(report, indent=2, allow_nan=False) + "\n", encoding="utf-8")
        print(json.dumps(_summary(report), indent=2, allow_nan=False))
        return 3

    frames = {
        symbol: pd.DataFrame(rows)
        for symbol, rows in dataset["instruments"].items()
    }
    parameters = registration["tunable_parameters"]
    constants = registration["fixed_indicator_constants"]
    risk_config = {
        "stop_atr_multiple": constants["stop_atr_multiple"],
        "target_atr_multiple": constants["target_atr_multiple"],
    }
    features = add_context(frames, parameters, constants)

    if registration["registration_id"] in {"ichimoku-mtf-v2-stateful", "ichimoku-mtf-v3-btc-regime"}:
        strategies = {
            "ICHIMOKU_MTF_STATEFUL": evaluate_stateful(
                features, "ichimoku_mtf_state", risk_config=risk_config
            ),
            "ICHIMOKU_MTF_VOLUME_ENTRY_GATE": evaluate_stateful(
                features,
                "ichimoku_mtf_state",
                entry_gate_col="volume_entry_gate",
                risk_config=risk_config,
            ),
            "CROSS_SECTIONAL_RS_STATEFUL": evaluate_stateful(
                features, "rs_rank_signal", risk_config=risk_config
            ),
            "EMA_50_200_STATEFUL": evaluate_stateful(
                features, "ema_cross_signal", risk_config=risk_config
            ),
            "DONCHIAN_20_STATEFUL": evaluate_stateful(
                features, "donchian_state", risk_config=risk_config
            ),
            "BUY_AND_HOLD_TRUE": evaluate_stateful(
                features, "buy_hold_signal", risk_config=risk_config,
                hold_to_test_end=True,
            ),
        }
        if registration["registration_id"] == "ichimoku-mtf-v3-btc-regime":
            strategies = {
                "ICHIMOKU_MTF_BTC_REGIME_RESTRICTED": evaluate_stateful(
                    features, "ichimoku_mtf_regime_state", risk_config=risk_config
                ),
                "ICHIMOKU_MTF_STATEFUL_V2_REFERENCE": strategies["ICHIMOKU_MTF_STATEFUL"],
                "BUY_AND_HOLD_TRUE": strategies["BUY_AND_HOLD_TRUE"],
            }
    else:
        strategies = {
            "ICHIMOKU_MTF_BREAKOUT_V1": evaluate(
                features, "signal", risk_config
            ),
            "ICHIMOKU_MTF_VOLUME_FILTER_V1": evaluate(
                features, "ichimoku_mtf_volume_signal", risk_config
            ),
            "CROSS_SECTIONAL_RS_ONE_BAR_V1": evaluate(
                features, "rs_rank_signal", risk_config
            ),
            "EMA_50_200_ONE_BAR_V1": evaluate(
                features, "ema_cross_signal", risk_config
            ),
            "DONCHIAN_20_ONE_BAR_V1": evaluate(
                features, "donchian_signal", risk_config
            ),
            "HOURLY_LONG_ONLY_ONE_BAR_V1": evaluate(
                features, "buy_hold_signal", risk_config
            ),
        }

    output = args.output or (
        "research/evidence/ichimoku-v3-report.json"
        if registration["registration_id"] == "ichimoku-mtf-v3-btc-regime"
        else (
            "research/evidence/ichimoku-v2-report.json"
            if registration["registration_id"] == "ichimoku-mtf-v2-stateful"
            else "research/evidence/ichimoku-v1-report.json"
        )
    )
    report = {
        "classification": "RESEARCH_ONLY",
        "registration_id": registration["registration_id"],
        "registration_sha256": registration["spec_sha256"],
        "dataset_quality": quality,
        "dataset_lock": dataset_lock,
        "dataset_comparison_status": comparison["dataset_comparison_status"],
        "strategies": strategies,
        "performance_gates": _performance_gates(registration, strategies),
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "promotion_status": "NOT_ELIGIBLE_STAGE2_UNCHANGED",
    }
    out = Path(output)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(
        json.dumps(report, indent=2, allow_nan=False) + "\n",
        encoding="utf-8",
    )
    print(json.dumps(_summary(report), indent=2, allow_nan=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
