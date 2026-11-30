# Innovation Protocol 2 — Timeframe Shift (4H / 1D)

Workflow: 46387238001
Artifact: 15361261486
Registration: innovation-timeframe-shift-v1
Registration file: research/evidence/innovation-timeframe-shift-v1.json
Classification: RESEARCH_ONLY
Dataset: V2 immutable OKX 1H artifact, exact V1/V2/V3 reference range and market-data hash
Dataset quality evaluated as-of the artifact's recorded retrieval timestamp.
Exact comparison: PASS_EXACT_REFERENCE
Stage 2 promotion: NOT_ELIGIBLE_STAGE2_UNCHANGED

## Resampling and data integrity

- 1H source: 17,520 bars per asset, 9 assets.
- 4H: 4,379 complete bars per asset; zero gaps, zero duplicate timestamps.
- 1D: 729 complete bars per asset; zero gaps, zero duplicate timestamps.
- Partial leading/trailing bars were dropped, never padded.
- Higher-timeframe state becomes available only after its actual close.
- All three timeframe regression tests passed, including mutation of future hourly candles to test 4H/1D no-look-ahead.
- 1H, 4H and 1D use the same exact source window and same fixed indicator/risk parameters. No parameter tuning.
- Cost proxy: 0.12% round trip. Funding/OI were not used in this experiment.

## OOS results

| Strategy | Trades | Win rate | PF | Mean net return/trade | MaxDD | Sharpe |
|---|---:|---:|---:|---:|---:|---:|
| 1H V2 reference | 1,859 | 39.11% | 0.9360 | -0.0545% | -21.32% | -0.3980 |
| 4H MTF + 1D context | 995 | 40.50% | 1.1457 | +0.2225% | -23.85% | +0.6802 |
| 1D MTF + fixed 168H context | 165 | 36.97% | 0.8967 | -0.4000% | -24.60% | +0.1213 |

4H mean net return was positive in 11 of 17 overlapping walk-forward folds. The 4H result is materially better than 1H and is the strongest candidate so far, but its PF remains below the fixed 1.2 threshold. PBO is UNAVAILABLE, so it cannot pass. 1D failed on PF and negative mean return; it also had five initial folds with zero trades.

## Acceptance

- 4H: FAIL — trade count 995 >=100, positive mean net return, MaxDD 23.85% <=25%, but PF 1.1457 <1.2 and PBO UNAVAILABLE.
- 1D: FAIL — PF 0.8967 <1.2 and mean net return is negative; PBO UNAVAILABLE.
- 1H V2 reference: FAIL — PF 0.9360 and negative mean return.
- Overall Innovation Protocol 2: COMPLETE; no timeframe meets the full gate.
- No V4 strategy version is created. No parameter retuning is permitted.

## Decision / handoff

The 4H MTF hypothesis is promising but not accepted. It is a research candidate only; it must not generate production signals or be promoted based on the positive mean alone. The next bounded experiment is Innovation Protocol 5 — Alternative Market: replay the exact same 4H rules and locked parameters on an independently eligible second venue or spot market, if public historical data, terms, regional eligibility and timestamps can be validated. Do not use an ineligible provider merely to obtain a second sample. If no valid alternative market exists, proceed to Honest Stop assessment rather than relaxing PF or PBO.
