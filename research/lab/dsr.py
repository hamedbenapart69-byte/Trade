"""Family-local Deflated Sharpe Ratio (DSR) diagnostics.

Implements Bailey & López de Prado (2014) using native-frequency OOS
portfolio returns. The registered candidate family and trial scope are
explicit; this is not a project-global multiple-testing correction.
"""
from __future__ import annotations

import math
from statistics import NormalDist

import numpy as np


def _series_map(rows: list[dict]) -> tuple[list[int], np.ndarray]:
    if not isinstance(rows, list) or not rows:
        raise ValueError("empty_return_series")
    timestamps: list[int] = []
    values: list[float] = []
    for row in rows:
        if not isinstance(row, dict) or "timestamp_ms" not in row or "return" not in row:
            raise ValueError("invalid_return_series_row")
        timestamp = int(row["timestamp_ms"])
        value = float(row["return"])
        if not math.isfinite(value):
            raise ValueError("non_finite_return")
        timestamps.append(timestamp)
        values.append(value)
    if len(set(timestamps)) != len(timestamps):
        raise ValueError("duplicate_return_timestamps")
    if timestamps != sorted(timestamps):
        raise ValueError("unsorted_return_timestamps")
    return timestamps, np.asarray(values, dtype=float)


def _moments(values: np.ndarray) -> tuple[float, float]:
    centered = values - float(np.mean(values))
    m2 = float(np.mean(centered ** 2))
    if m2 <= 0.0:
        raise ValueError("zero_return_variance")
    skewness = float(np.mean(centered ** 3) / (m2 ** 1.5))
    kurtosis_non_excess = float(np.mean(centered ** 4) / (m2 ** 2))
    if not math.isfinite(skewness) or not math.isfinite(kurtosis_non_excess):
        raise ValueError("invalid_return_moments")
    return skewness, kurtosis_non_excess


def compute_dsr(
    candidate_return_series: dict[str, list[dict]],
    target_candidate: str,
    expected_candidates: list[str],
    registration: dict,
    *,
    periods_per_year: float,
) -> dict:
    """Compute family-local DSR; does not alter the registered performance gate."""
    method = registration.get("method", {}) if isinstance(registration, dict) else {}
    if registration.get("registration_id") != "dsr-cscv-v1.0":
        return {"status": "UNAVAILABLE_INVALID_REGISTRATION", "dsr_probability": None}
    if method.get("name") != "BAILEY_LOPEZ_DE_PRADO_DEFLATED_SHARPE_RATIO_2014":
        return {"status": "UNAVAILABLE_UNSUPPORTED_METHOD", "dsr_probability": None}
    candidate_count = int(method.get("candidate_count", 0))
    if candidate_count != len(expected_candidates) or candidate_count < 2:
        return {"status": "UNAVAILABLE_CANDIDATE_COUNT_MISMATCH", "dsr_probability": None}
    if set(candidate_return_series) != set(expected_candidates) or target_candidate not in expected_candidates:
        return {"status": "UNAVAILABLE_CANDIDATE_UNIVERSE_MISMATCH", "dsr_probability": None}
    if not math.isfinite(periods_per_year) or periods_per_year <= 0.0:
        return {"status": "UNAVAILABLE_INVALID_ANNUALIZATION", "dsr_probability": None}

    try:
        parsed = {name: _series_map(candidate_return_series[name]) for name in expected_candidates}
    except (TypeError, ValueError, OverflowError) as exc:
        return {"status": "UNAVAILABLE_INVALID_RETURN_SERIES", "reason": str(exc), "dsr_probability": None}

    reference_timestamps = parsed[target_candidate][0]
    if len(reference_timestamps) < 30:
        return {"status": "UNAVAILABLE_INSUFFICIENT_OBSERVATIONS", "sample_size": len(reference_timestamps), "dsr_probability": None}
    if any(parsed[name][0] != reference_timestamps for name in expected_candidates):
        return {"status": "UNAVAILABLE_MISMATCHED_OOS_GRID", "dsr_probability": None}

    returns = {name: parsed[name][1] for name in expected_candidates}
    per_period_sharpes: dict[str, float] = {}
    for name, values in returns.items():
        std = float(np.std(values, ddof=1))
        if not math.isfinite(std) or std <= 0.0:
            return {"status": "UNAVAILABLE_ZERO_VARIANCE_CANDIDATE", "candidate": name, "dsr_probability": None}
        per_period_sharpes[name] = float(np.mean(values) / std)

    target_returns = returns[target_candidate]
    observed_sr = per_period_sharpes[target_candidate]
    skewness, kurtosis_non_excess = _moments(target_returns)
    candidate_sr_values = np.asarray(list(per_period_sharpes.values()), dtype=float)
    sr_variance = float(np.var(candidate_sr_values, ddof=1))
    if not math.isfinite(sr_variance) or sr_variance < 0.0:
        return {"status": "UNAVAILABLE_INVALID_CANDIDATE_SR_VARIANCE", "dsr_probability": None}

    n_trials = candidate_count
    gamma = float(method.get("euler_mascheroni_constant", 0.5772156649015329))
    normal = NormalDist()
    extreme_value_adjustment = (
        (1.0 - gamma) * normal.inv_cdf(1.0 - 1.0 / n_trials)
        + gamma * normal.inv_cdf(1.0 - 1.0 / (n_trials * math.e))
    )
    expected_max_sr = math.sqrt(sr_variance) * extreme_value_adjustment
    denominator_squared = 1.0 - skewness * observed_sr + ((kurtosis_non_excess - 1.0) / 4.0) * (observed_sr ** 2)
    if not math.isfinite(denominator_squared) or denominator_squared <= 0.0:
        return {"status": "UNAVAILABLE_INVALID_PSR_DENOMINATOR", "dsr_probability": None}
    dsr_z = (observed_sr - expected_max_sr) * math.sqrt(len(target_returns) - 1) / math.sqrt(denominator_squared)
    dsr_probability = float(normal.cdf(dsr_z))

    corr_values: list[float] = []
    for index, left in enumerate(expected_candidates):
        for right in expected_candidates[index + 1:]:
            left_values, right_values = returns[left], returns[right]
            if float(np.std(left_values)) > 0.0 and float(np.std(right_values)) > 0.0:
                correlation = float(np.corrcoef(left_values, right_values)[0, 1])
                if math.isfinite(correlation):
                    corr_values.append(correlation)

    threshold = float(method.get("significance_threshold", 0.95))
    return {
        "status": "COMPUTED",
        "scope": method.get("trial_scope", "FAMILY_LOCAL"),
        "target_candidate": target_candidate,
        "candidate_count": n_trials,
        "candidate_sharpes_per_period": per_period_sharpes,
        "candidate_sharpe_variance": sr_variance,
        "observed_sharpe_per_period": observed_sr,
        "observed_sharpe_annualized": observed_sr * math.sqrt(periods_per_year),
        "expected_max_sharpe_per_period": expected_max_sr,
        "expected_max_sharpe_annualized": expected_max_sr * math.sqrt(periods_per_year),
        "sample_size": int(len(target_returns)),
        "skewness": skewness,
        "kurtosis_non_excess": kurtosis_non_excess,
        "dsr_z": dsr_z,
        "dsr_probability": dsr_probability,
        "significance_threshold": threshold,
        "significance_status": "PASS_95PCT" if dsr_probability >= threshold else "BELOW_95PCT",
        "mean_pairwise_candidate_return_correlation": float(np.mean(corr_values)) if corr_values else None,
        "pairwise_candidate_correlation_count": len(corr_values),
        "correlation_adjustment": "NONE; N treated as independent trials per preregistration",
        "annualization_periods_per_year_display_only": periods_per_year,
        "diagnostic_only": True,
    }
