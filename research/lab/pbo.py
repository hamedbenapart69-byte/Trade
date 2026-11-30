"""Combinatorially symmetric cross-validation for RESEARCH_ONLY strategy selection."""
from __future__ import annotations

from itertools import combinations
import math
from typing import Any


def _sharpe(values: list[float], periods_per_year: float) -> float | None:
    if len(values) < 2:
        return None
    mean = sum(values) / len(values)
    variance = sum((value - mean) ** 2 for value in values) / (len(values) - 1)
    if not math.isfinite(variance) or variance < 0:
        return None
    if variance == 0:
        return 0.0
    return mean / math.sqrt(variance) * math.sqrt(periods_per_year)


def compute_pbo_cscv(
    series_by_candidate: dict[str, list[dict[str, Any]]],
    *,
    block_count: int = 12,
    periods_per_year: float = 365.0 * 24.0 / 4.0,
    minimum_observations_per_block: int = 10,
) -> dict:
    """Estimate PBO using equal contiguous blocks and all half-sample CSCV splits.

    The selected in-sample winner is ranked against the full candidate universe
    on the complementary blocks. Ties receive average ranks. PBO is the fraction
    of splits where the in-sample winner ranks below the OOS median.
    """
    names = sorted(series_by_candidate)
    if len(names) < 4:
        return {"status": "UNAVAILABLE", "reason": "fewer_than_four_candidates"}
    if block_count < 8 or block_count % 2:
        return {"status": "UNAVAILABLE", "reason": "block_count_must_be_even_and_at_least_eight"}
    if not math.isfinite(periods_per_year) or periods_per_year <= 0:
        return {"status": "UNAVAILABLE", "reason": "invalid_annualization"}

    timestamp_grid: list[int] | None = None
    values_by_candidate: dict[str, list[float]] = {}
    for name in names:
        rows = series_by_candidate[name]
        if not isinstance(rows, list) or not rows:
            return {"status": "UNAVAILABLE", "reason": f"empty_return_series:{name}"}
        timestamps: list[int] = []
        values: list[float] = []
        for row in rows:
            if not isinstance(row, dict):
                return {"status": "UNAVAILABLE", "reason": f"invalid_return_row:{name}"}
            timestamp = row.get("timestamp_ms")
            value = row.get("return")
            if not isinstance(timestamp, int) or not isinstance(value, (int, float)):
                return {"status": "UNAVAILABLE", "reason": f"invalid_return_fields:{name}"}
            if not math.isfinite(float(value)):
                return {"status": "UNAVAILABLE", "reason": f"nonfinite_return:{name}"}
            timestamps.append(timestamp)
            values.append(float(value))
        if timestamps != sorted(timestamps) or len(set(timestamps)) != len(timestamps):
            return {"status": "UNAVAILABLE", "reason": f"unordered_or_duplicate_timestamps:{name}"}
        if timestamp_grid is None:
            timestamp_grid = timestamps
        elif timestamps != timestamp_grid:
            return {"status": "UNAVAILABLE", "reason": "candidate_timestamp_grid_mismatch"}
        values_by_candidate[name] = values

    assert timestamp_grid is not None
    n = len(timestamp_grid)
    if n < block_count * minimum_observations_per_block:
        return {
            "status": "UNAVAILABLE",
            "reason": "insufficient_observations_for_equal_blocks",
            "observations": n,
            "required_minimum": block_count * minimum_observations_per_block,
        }

    base, remainder = divmod(n, block_count)
    blocks: list[list[int]] = []
    offset = 0
    for block_index in range(block_count):
        size = base + (1 if block_index < remainder else 0)
        blocks.append(list(range(offset, offset + size)))
        offset += size

    half = block_count // 2
    split_count = 0
    overfit_count = 0
    selected_counts = {name: 0 for name in names}
    lambdas: list[float] = []
    selected_ranks: list[float] = []

    for in_sample_blocks in combinations(range(block_count), half):
        in_set = set(in_sample_blocks)
        in_indices = [index for block_id in in_sample_blocks for index in blocks[block_id]]
        out_indices = [
            index
            for block_id in range(block_count)
            if block_id not in in_set
            for index in blocks[block_id]
        ]
        in_scores = {
            name: _sharpe([values_by_candidate[name][i] for i in in_indices], periods_per_year)
            for name in names
        }
        out_scores = {
            name: _sharpe([values_by_candidate[name][i] for i in out_indices], periods_per_year)
            for name in names
        }
        if any(value is None or not math.isfinite(value) for value in in_scores.values()):
            return {"status": "UNAVAILABLE", "reason": "invalid_in_sample_sharpe"}
        if any(value is None or not math.isfinite(value) for value in out_scores.values()):
            return {"status": "UNAVAILABLE", "reason": "invalid_out_of_sample_sharpe"}

        # Deterministic in-sample selection; ties resolve by lexical candidate ID.
        selected = sorted(names, key=lambda name: (-float(in_scores[name]), name))[0]
        selected_counts[selected] += 1

        selected_oos = float(out_scores[selected])
        strictly_lower = sum(float(out_scores[name]) < selected_oos for name in names)
        tied = sum(float(out_scores[name]) == selected_oos for name in names)
        average_rank = strictly_lower + (tied + 1.0) / 2.0
        omega = (average_rank - 0.5) / len(names)
        omega = min(max(omega, 1e-12), 1.0 - 1e-12)
        logit = math.log(omega / (1.0 - omega))
        lambdas.append(logit)
        selected_ranks.append(average_rank)
        if logit <= 0.0:
            overfit_count += 1
        split_count += 1

    pbo = overfit_count / split_count if split_count else None
    return {
        "status": "COMPUTED",
        "method": "CSCV_HALF_SPLITS_LOGIT_RELATIVE_OOS_RANK",
        "selection_metric": "ANNUALIZED_SHARPE",
        "block_count": block_count,
        "blocks_per_split": half,
        "candidate_count": len(names),
        "candidate_ids": names,
        "observation_count": n,
        "minimum_block_observations": min(len(block) for block in blocks),
        "split_count": split_count,
        "overfit_split_count": overfit_count,
        "pbo": pbo,
        "threshold": 0.5,
        "gate_status": "PASS" if pbo is not None and pbo < 0.5 else "FAIL",
        "mean_selected_oos_rank": sum(selected_ranks) / len(selected_ranks),
        "mean_selected_oos_logit_rank": sum(lambdas) / len(lambdas),
        "selection_frequency": {
            name: selected_counts[name] / split_count for name in names
        },
        "timestamp_start_ms": timestamp_grid[0],
        "timestamp_end_ms": timestamp_grid[-1],
        "diagnostic_scope": "RETROSPECTIVE_FIXED_4H_LONG_ONLY_CANDIDATE_FAMILY",
        "limitations": [
            "PBO is a selection-bias diagnostic over the explicitly registered candidate family, not an independent live validation.",
            "The result is only as complete as the preregistered candidate universe.",
            "All candidates must share the same timestamp grid and fixed portfolio execution model.",
        ],
    }
