# RESEARCH_ONLY Quant Lab — V2 SLRP outcome

Run: 46381825323
Artifact: 15359945851
Artifact file: research-only-okx-nine-asset-v2
Classification: RESEARCH_ONLY
Generated at: 2026-11-30T08:35:33Z
Registration: ichimoku-mtf-v2-stateful
Registration SHA256: f418d677d07aaef2e928850188abc82b267fab65b9e3db69820b839e0b68e7b4
Dataset market-data SHA256: c2cfaa9282069345f561d02d6041c5583394e8dc1da32969b0fbd1d22b1740a5
V1 reference comparison: PASS_EXACT_REFERENCE
Stage 2 promotion: NOT_ELIGIBLE_STAGE2_UNCHANGED

## Data acceptance

- 9/9 registered OKX USDT perpetual instruments.
- 17,520 hourly bars per asset; 157,680 bars total.
- Coverage: 100% for each instrument.
- Hourly gaps: 0 for each instrument.
- Duplicate timestamps: 0.
- Invalid OHLC/quote-volume rows: 0.
- Exact V1 comparison range and market-data content hash: PASS.
- Single-venue OHLCV only. Funding and OI were not part of this dataset.

## V2 performance — OOS only

| Strategy | Trades | Win rate | PF | Mean net return/trade | MaxDD | Sharpe |
|---|---:|---:|---:|---:|---:|---:|
| Ichimoku MTF stateful | 1,859 | 39.11% | 0.9360 | -0.0545% | -21.32% | -0.398 |
| Ichimoku MTF + volume entry gate | 1,410 | 39.43% | 0.8882 | -0.1025% | -22.25% | -0.739 |
| Cross-sectional RS stateful | 5,502 | 38.59% | 0.7655 | -0.1401% | -57.75% | -6.597 |
| EMA 50/200 stateful | 1,425 | 37.96% | 0.7757 | -0.2180% | -31.57% | -2.298 |
| Donchian 20 stateful | 4,501 | 39.55% | 0.8643 | -0.1250% | -52.98% | -1.897 |
| True Buy & Hold (test-window lifecycle) | 153 | 39.87% | 0.7776 | -3.0163% | -71.03% | -0.557 |

Costs: fee 0.04% per side + slippage 0.02% per side = 0.12% round trip. No leverage; 1/9 notional per asset slot. Funding remains UNAVAILABLE_NOT_INCLUDED. DSR, PBO and Brier remain UNAVAILABLE; no inference is made from missing metrics.

## SLRP — Stage V2

- Acceptance: at least 100 OOS trades, PF >= 1.2, MaxDD <= 25%, PBO < 0.5; no tuning on test.
- V1: FAIL — one-bar holding and event-only MTF confirmation did not produce a representative strategy lifecycle; only one Ichimoku OOS trade, zero volume-gated trades.
- V2: FAIL — the main Ichimoku model has 1,859 trades but PF 0.9360 (<1.2), mean net return -0.0545% per trade, and Sharpe -0.398. The volume-gated variant is worse at PF 0.8882. PBO is UNAVAILABLE, so the full acceptance gate cannot pass.
- Diagnosis: D2_ASSUMPTION (trend alignment alone is not a sufficient edge hypothesis); D5_REGIME (main Ichimoku PF was below 1.0 in 11 of 17 overlapping OOS folds, while only 7 folds had positive mean trade return); D4_THRESHOLD is not used to relax thresholds. This is evidence of instability, not proof that a particular regime filter will work.
- V3: PREREGISTERED — BTC 1H EMA50/EMA200 regime-aligned Ichimoku state. This changes the market-regime assumption, not the Ichimoku/ATR parameter values. V3 must be tested against the same exact data window and directly compared with V2.
- Active: V3 research pending CI and artifact review.
- Handoff: run V3; if it fails, do not create V4. Execute the Innovation Protocol / Honest Stop assessment.

## Statistical honesty and caveats

The walk-forward tests are overlapping by design (6m context / 2m test / 1m step), with latest-fold predictions retained per symbol/hour. This report is not an independent-fold estimate. PBO and DSR are not implemented in this report. Sharpe is computed on a complete hourly OOS grid, with equal weighting across active asset signals and zero return when no signal. These are research diagnostics, not production acceptance evidence. No orders were placed.
