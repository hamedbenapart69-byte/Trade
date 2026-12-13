# Analytical OOS — addendum 3 (run on merged main Core/observations + liquidity pools)

Label: PROXY (real archive data, Binance Vision USDM perp 4h, 9 symbols, 129,510 bars; walk-forward OOS pooled; gates and costs unchanged).
Result file: `2026-12-13-analytical-oos-v4-merged-core-result.json` (input manifest embedded, sha256 per series).
Tree: branch `feat/analytical-engine-v03-20261208` @ `4d35370d` (main's Core v0.1 + observations merged). Live-replay: 318 confirmed chart patterns checked, 0 dropped. Repaint check: 1266 overlaps, 4 vanished converging-pattern observations (sliding last-3-swings property, not look-ahead).

## Verdict: no path passes the V21 gates. Release stays BLOCKED.

| set | OOS n | WR | PF | DSR_Z | PBO | gate |
|---|---|---|---|---|---|---|
| ALL_ANALYTICAL | ~20.7k | 0.402 | 1.048 | 0.33 | 0.27 | FAIL (WR, PF, DSR) |
| ALL_ANALYTICAL+F_ALL | — | 0.425 | 1.220 | 2.67 | 0.21 | FAIL (WR, PF) |
| CHART_PATTERN | 204 | 0.578 (CI 0.51–0.64) | 1.734 (CI 1.21–2.48) | 2.49 | 0.86 | FAIL (PBO only) |
| LIQUIDITY_POOL (N=405 trials) | 1049 | 0.341 | 0.881 | -3.66 | 0.21 | FAIL |
| LIQUIDITY_POOL+F_ALL | 153 | 0.425 | 0.811 | -1.71 | 0.92 | FAIL |
| BASELINE_RANDOM | — | 0.330 | 0.894 | -3.71 | 0.03 | FAIL |

## Findings
1. **Liquidity-pool sweep-and-reclaim: no edge.** Worse than random baseline on PF; expectancy CI includes/lies below 0 (-0.0016, CI [-0.0034, 0.0003]); no filter rescues it (F_ALL: NO_MEASURABLE_VALUE). Hypothesis rejected as pre-registered (SLRP Addendum B); not tuned afterwards.
2. **CHART_PATTERN is the only path near the gates, but is NOT a signal.**
   - Fails PBO (0.86): in-sample config ranking does not carry over, and per-fold samples are 15–28 trades.
   - n=204 OOS trades; max drawdown (additive) 56.5%.
   - Positive in every OOS year (PF 1.10, 2.49, 2.52, 1.72, 1.33) and both directions (LONG PF 1.34, SHORT PF 2.29), but 2026 WR is 0.46 and the PF trend is down.
   - It moved from n=328 / WR 0.527 / PF 1.28 (v1 run) to n=204 / WR 0.578 / PF 1.73 after main's Core/observation changes. A large result swing from an implementation change is fragility evidence, not confirmation.
   - It is one of 56 evaluated sets and the OOS windows have been inspected repeatedly; the figures are not multiplicity-corrected beyond the per-set DSR.
   - Action: treated as a hypothesis for forward (unseen-data) shadow tracking only. No threshold changes.
3. Calibration (Brier): NOT_APPLICABLE (no probability forecasts; analytical_score=null, NOT_CALIBRATED).
4. Composite filters F_MTF/F_ALL still show value on ALL_ANALYTICAL/PRICE_ACTION (see addendum 1/2) but the best profile still fails WR and PF.

Release state unchanged: `signals_enabled=false`, `release_decision=BLOCKED*`, `actionable_signal_count=0`, `order_execution_enabled=false`.
