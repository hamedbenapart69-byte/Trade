# RESEARCH_ONLY Quant Lab — V2 SLRP outcome (corrected unique-OOS run)

Run: 46405721184
Artifact: 15372381210
Artifact file: research-only-okx-nine-asset-v2
Classification: RESEARCH_ONLY
Generated at: 2026-11-30T11:04:36Z
Registration: ichimoku-mtf-v2-stateful
Registration SHA256: 6b4d3d1b128b1fa8b9167ad0528fe8b4dcebce42b327a19c365e662af0a179fb
Dataset raw artifact SHA256: c5c29d83dc708613447aeb439e0838e9326a65ba017f24fd786893a18fa07a8c
Dataset market-data SHA256: c2cfaa9282069345f561d02d6041c5583394e8dc1da32969b0fbd1d22b1740a5
V1 reference comparison: PASS_EXACT_REFERENCE
Stage 2 promotion: NOT_ELIGIBLE_STAGE2_UNCHANGED

The earlier V2 artifact (run 46381825323) is retained for provenance but superseded for active diagnosis. This corrected run uses unique latest-fold OOS ownership and the true Buy & Hold lifecycle.

## Data acceptance

- 9/9 registered OKX USDT perpetual instruments.
- 17,520 hourly bars per asset; 157,680 bars total.
- Coverage: 100% for each instrument.
- Hourly gaps: 0 for each instrument.
- Duplicate timestamps: 0.
- Invalid OHLC/quote-volume rows: 0.
- Exact V1 comparison range and market-data content hash: PASS.
- History endpoint pagination uses the documented 100-row limit; recent candles use the documented 300-row limit.
- Single-venue OHLCV only. Funding and OI are not part of this V2 dataset.

## V2 performance — corrected OOS only

| Strategy | Trades | Win rate | PF | Mean net return/trade | MaxDD | Sharpe |
|---|---:|---:|---:|---:|---:|---:|
| Ichimoku MTF stateful | 1,858 | 39.40% | 0.9493 | -0.0427% | -21.59% | -0.4131 |
| Ichimoku MTF + volume entry gate | 1,407 | 39.66% | 0.8986 | -0.0921% | -22.38% | -0.7473 |
| Cross-sectional RS stateful | 5,497 | 38.64% | 0.7660 | -0.1393% | -57.91% | -6.6266 |
| EMA 50/200 stateful | 1,401 | 37.83% | 0.7639 | -0.2278% | -31.79% | -2.3181 |
| Donchian 20 stateful | 4,454 | 39.76% | 0.8638 | -0.1245% | -53.20% | -1.9135 |
| True Buy & Hold (test-window lifecycle) | 153 | 42.48% | 0.6944 | -2.8269% | -71.48% | -0.5784 |

Costs: fee 0.04% per side + slippage 0.02% per side = 0.12% round trip. No leverage; 1/9 notional per asset slot. Funding remains UNAVAILABLE_NOT_INCLUDED. DSR, PBO and Brier remain UNAVAILABLE; no inference is made from missing metrics.

## Walk-forward accounting correction

- 6m context / 2m test / 1m step; 17 folds.
- The later fold owns the overlap. Each fold scores only its unique OOS interval up to the next fold's test start; the final fold scores its complete 2m test window.
- No duplicate OOS timestamps or overlapping trade lifecycles are included in the scored series.
- Each fold is independently reset at its scored ownership interval. Any open position is force-closed at that interval's end with round-trip costs applied.
- Ichimoku PF was below 1.0 in 12/17 folds; positive mean trade return occurred in 5/17 folds.

## SLRP — Stage V2

- Acceptance: at least 100 OOS trades, PF >= 1.2, MaxDD <= 25%, PBO < 0.5; positive net mean required; no tuning on test.
- V1: FAIL — one-bar holding and event-only MTF confirmation did not produce a representative strategy lifecycle; only one Ichimoku OOS trade, zero volume-gated trades.
- V2: FAIL — main Ichimoku PF 0.9493 (<1.2), mean net return -0.0427% per trade, Sharpe -0.4131. The volume-gated variant is worse at PF 0.8986. Other fixed baselines also fail core PF/expectancy gates.
- Diagnosis: D2_ASSUMPTION (trend alignment alone is not a sufficient edge hypothesis); D5_REGIME (Ichimoku PF <1 in 12/17 unique OOS folds, positive mean in 5/17); D3_IMPLEMENTATION was repaired for unique OOS fold ownership and true Buy & Hold lifecycle before this accepted V2 run. D4 thresholds were not relaxed.
- V3: PREREGISTERED — BTC 1H EMA50/EMA200 regime-aligned Ichimoku state, using the corrected V2 diagnosis (source run 46405721184, artifact 15372381210). This changes the market-regime assumption, not the Ichimoku/ATR parameter values.
- Active: V3 research pending CI and artifact review.
- Handoff: run V3; if it fails, do not create V4. Execute the Innovation Protocol / Honest Stop assessment.

## Statistical honesty and caveats

The 17 folds use unique latest-fold OOS ownership, not overlapping scored observations. Sharpe is computed on the complete hourly OOS grid, with equal weighting across active asset signals and zero return when no signal. PBO and DSR are not implemented in this report. Brier is unavailable because there is no calibrated probability model. Funding is not included. This is not an independent-provider or production acceptance result. No orders were placed.
