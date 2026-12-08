# SLRP — Evaluation Framework (EF) v1
Branch: feat/analytical-engine-v03-20261208. Baseline: #208 head 3b4e2636 + #205 head 17e5c4d0 (merge e9f6d91b).

## Objective
An independent C++ library that decides, with pre-registered rules, whether an analytical module adds
measurable out-of-sample value. It must not depend on the Core, C10, risk gate or Telegram.

## Pre-registered rules (fixed before any result; never tuned on OOS)
- V21 gates (unchanged): OOS WR > 0.50, PF > 1.40, PBO < 0.40, DSR_Z > 1.00.
- Minimum sample for any verdict: n_trades >= 30, otherwise INSUFFICIENT_SAMPLE (never PASS).
- Execution: signal confirmed at bar close -> entry at NEXT bar open. Same-bar stop+target -> stop first.
  Gap through stop fills at the open (worse price). Stop on the wrong side of entry -> trade rejected.
- Costs: commission 0.04% and slippage 0.02%, interpreted PER SIDE (the conservative reading; round trip 0.12%).
  The favourable round-trip reading is NOT used. Funding is applied only if a real per-bar series is supplied;
  otherwise the result is labelled funding=UNAVAILABLE.
- Walk-forward: train/test windows half-open, test windows disjoint, embargo >= max holding bars, trades must exit
  inside their test window or are discarded (counted).
- DSR_Z: Bailey-Lopez de Prado, raw kurtosis, N = number of configurations actually tried.
- PBO: CSCV, S = 16 blocks, metric = Sharpe, needs >= 2 configurations.
- CIs: Wilson (win rate), deterministic percentile bootstrap B = 2000, seed fixed in the call.
- Ablation verdicts: ADDS_VALUE only if the bootstrap 95% CI of (full - without) expectancy has lower bound > 0 and n >= 30.
  Otherwise NO_MEASURABLE_VALUE or INSUFFICIENT_SAMPLE. Complexity without measurable value is reported as such.
- Baselines: seeded random-entry and SMA-trend with identical costs/execution.

## Numeric acceptance for EF v1 (tests)
1. Normal cdf/inverse accurate to 1e-6 at reference points.
2. Trade simulator: entry=next open; costs exact to 1e-12; same-bar rule; gap rule; no dependence on bars after exit.
3. Walk-forward folds leak-free by construction and by an independent checker; checker rejects crafted leaks.
4. PBO on pure noise configurations in [0.35, 0.65]; on one planted dominant configuration < 0.15.
5. DSR_Z decreases monotonically as N trials grows; equals plain PSR z at N = 1.
6. Random baseline on a driftless random walk: PF < 1.0 after costs (cost drag visible).
7. Planted-edge series: ablation returns ADDS_VALUE for the edge module and NO_MEASURABLE_VALUE for a noise module.
8. Determinism: identical inputs -> byte-identical JSON output.
v2 is built only after a measured v1 failure (D1-D6 diagnosis recorded).
