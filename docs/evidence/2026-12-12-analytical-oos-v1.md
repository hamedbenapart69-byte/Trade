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

## Addendum — live-replay check and context filters (v2, same day)
- **Correction:** every one of the 529 CONFIRMED geometric observations was reproduced when the analysis was re-run exactly as of its confirmation bar (0 dropped). The 4 "vanishing" cases are a sliding last-3-swings window property (the pattern is displaced by later swings), not look-ahead. CHART_PATTERN is live-faithful; the earlier "UNRELIABLE" flag is withdrawn. Persistence of old patterns in later calls is NOT guaranteed (design property of the v0.2 detector).
- New module `analytical_context.hpp` (21 tests incl. prefix-invariance and future-mutation tests). Filters pre-registered in `docs/plans/2026-12-12-context-filters-slrp-v1.md`; 7 variants × 9 configs = 54 DSR trials.
- Result file: `2026-12-12-analytical-oos-v2-context-filters-result.json`.
- Filters with CI>0 on OOS expectancy vs unfiltered (ADDS_VALUE): F_MTF and F_ALL (on ALL_ANALYTICAL and PRICE_ACTION), F_RELVOL (PRICE_ACTION). F_FUND, F_REGIME, F_TAKER, and all filters on CORE_STRUCTURE/CHART_PATTERN: NO_MEASURABLE_VALUE. Caveat: 24 filter tests, CIs not multiplicity-corrected; positives are correlated.
- Best gate profile: ALL_ANALYTICAL+F_ALL n=3552, WR 0.425, PF 1.224, DSR_Z 2.65, PBO 0.17 → still FAIL (WR>0.50 and PF>1.40 not met). No path passes. Release remains BLOCKED.

## Addendum 2 — confluence variants (v3; DSR trials 81; file `…-v3-confluence-result.json`)
- F_CONF (≥2 independent families agreeing within 12 bars): NO_MEASURABLE_VALUE on every base set → family confluence alone is not evidence-bearing here (falsified).
- F_MTF_CONF: ADDS_VALUE on ALL_ANALYTICAL and PRICE_ACTION only, weaker than F_MTF/F_ALL; n=5459, WR 0.410, PF 1.163 → FAIL.
- Best profile remains ALL_ANALYTICAL+F_ALL: WR 0.425, PF 1.224, DSR_Z 2.57, PBO 0.17, maxDD(additive) 2.45 → FAIL (WR, PF). No path passes; BLOCKED.
- L1/L2/L3-status audit: `cpp-stage1-live` runs every 4h on main; run 48932865993 (2026-12-12 04:49Z) = success, `L2_ARTIFACT_CREATED instruments=9`, `TELEGRAM_OUTBOX … status=DELIVERED http=200 message_id=147` (VERIFIED from CI log). C10 daily report and the analytical evidence annex are NOT in main yet (PRs #202/#204/#205/#210 await owner review; main requires 1 approving review).
