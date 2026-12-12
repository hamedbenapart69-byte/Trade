# Analytical Core + Observations v0.2 — real-data walk-forward (EF v1) — 2026-12-12

Status: **NO PATH PASSES the V21 gates. Release stays BLOCKED.** Evidence class: REAL data, archive provenance (Class E), PROXY for production (no live fills).

## Inputs
- 9 USDT-M perpetuals, 4h, data.binance.vision archive (branch `research-data/v3-run-46500719065`), 2020-01..2026-10, funding applied (REAL).
- Split at gaps into 11 contiguous series (129,510 bars). Hashes: `2026-12-12-analytical-oos-v1-input-manifest.json`.
- Converter: `tools/research/parquet_to_probe_csv.py`. Runner: `cpp/apps/analytical_eval_probe` (read-only research probe, not production).

## Pre-registered protocol (SLRP v1, unchanged)
Stop = structural invalidation level (not optimised); target = rr∈{1,1.5,2}; hold∈{12,24,48} bars → 9 configs (N=9 for DSR); entry next-bar open; costs 0.04%+0.02% per side; anchored WF (min 730d train, 182d test, 8d embargo), 9 folds, leak checker PASS; config chosen by in-sample Sharpe only.

## OOS results (pooled, all gates fixed: WR>0.50, PF>1.40, PBO<0.40, DSR_Z>1.00)
| Path | OOS n | WR | PF | DSR_Z | PBO | Verdict |
|---|---|---|---|---|---|---|
| CORE_STRUCTURE | 5799 | 0.437 | 1.052 | 0.53 | 0.33 | FAIL |
| CORE_CANDLE | 2934 | 0.343 | 0.967 | -1.44 | 0.12 | FAIL |
| PRICE_ACTION | 10285 | 0.419 | 1.015 | -0.59 | 0.57 | FAIL |
| CHART_PATTERN | 328 | 0.527 | 1.281 (CI 0.96–1.70) | 1.22 | 0.73 | FAIL (PF, PBO) |
| ALL_ANALYTICAL | 19387 | 0.404 | 1.046 | 0.90 | 0.25 | FAIL |
| BASELINE_RANDOM | 1799 | 0.330 | 0.894 | -3.71 | 0.03 | FAIL |
| BASELINE_SMA_TREND | 6019 | 0.358 | 0.975 | -2.92 | 0.00 | FAIL |

- Versus random baseline: ALL, CORE_STRUCTURE, PRICE_ACTION, CHART_PATTERN have a positive expectancy delta with bootstrap CI > 0. Versus SMA-trend none is significant. This is "better than random", not "tradeable".
- Ablation (module level, inside ALL OOS): every module with enough samples is NO_MEASURABLE_VALUE; geometric patterns with n<30 are INSUFFICIENT_SAMPLE.
- Observation: SHORT side is profitable, LONG side is not, for most paths (also for the random baseline) — a regime/period property of the sample, not an edge. NOT_VERIFIED beyond this sample.
- Brier/calibration: NOT_APPLICABLE (no probability forecasts; analytical_score=null, NOT_CALIBRATED).

## Non-repainting check on real data (consecutive stride-100 calls, overlap compared)
1266 overlap checks. Price-action, structure and candle families: 0 violations. **4 violations, all in converging geometric patterns** (2× ASCENDING_TRIANGLE, 1× RISING_WEDGE, 1× SYMMETRICAL_TRIANGLE): a CONFIRMED observation vanished without trace in a later call. Defect in the v0.2 converging-pattern detector; CHART_PATTERN results are therefore flagged UNRELIABLE until fixed. (A first run reported 449 violations; that was an off-by-one in my own check window, fixed and re-run.)

## Limits
Only the 4h OHLCV+funding path was tested. OI, taker-volume, MTF, liquidity-zone and volatility-regime modules are not yet implemented/evaluated. Archive data, not independently re-verified by me.
