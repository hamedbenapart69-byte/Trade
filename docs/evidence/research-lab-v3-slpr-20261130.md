# RESEARCH_ONLY Quant Lab — V3 SLRP outcome

Workflow: 46383887184
Artifact: 15360267096
Registration: ichimoku-mtf-v3-btc-regime
Classification: RESEARCH_ONLY
Data quality: PASS
Dataset market-data SHA256: c2cfaa9282069345f561d02d6041c5583394e8dc1da32969b0fbd1d22b1740a5
V1/V2/V3 exact content comparison: PASS
Stage 2 promotion: NOT_ELIGIBLE_STAGE2_UNCHANGED

## V3 results — OOS only

| Strategy | Trades | Win rate | PF | Mean net return/trade | MaxDD | Sharpe |
|---|---:|---:|---:|---:|---:|---:|
| BTC-regime-restricted Ichimoku MTF | 1,721 | 38.99% | 0.9522 | -0.0406% | -18.47% | -0.2461 |
| Unfiltered V2 Ichimoku MTF reference | 1,859 | 39.11% | 0.9360 | -0.0545% | -21.32% | -0.3980 |
| True Buy & Hold | 153 | 39.87% | 0.7776 | -3.0163% | -71.03% | -0.5566 |

V3 improves relative to V2 on PF (+0.0162), mean net return (+0.0139 percentage points per trade), MaxDD (3.08 percentage points lower) and Sharpe (+0.1519), while trade count falls by 138. However, V3 mean net return remains negative and PF remains below 1.0, far below the preregistered PF >= 1.2 gate. Win rate remains below 40%. DSR, PBO and Brier remain UNAVAILABLE; funding remains UNAVAILABLE_NOT_INCLUDED.

## Hypothesis evaluation

- H1: FAIL. V3 PF exceeds V2 PF, but mean net return is still negative; the hypothesis required positive expectancy and >=100 trades.
- H2: PARTIAL SUPPORT, NOT A PASS. MaxDD improved from 21.32% to 18.47% and remains below the 25% ceiling, but this alone does not establish positive edge.
- H3: PASS FOR THE TESTED IMPLEMENTATION. Regression test mutated future BTC candles after timestamp t and confirmed the BTC regime and V3 signal at t were unchanged. This is a targeted no-look-ahead test, not a full formal proof.

## SLRP — V3

- Acceptance: at least 100 OOS trades, PF >= 1.2, MaxDD <= 25%, PBO < 0.5, and positive mean net return versus V2.
- V1: FAIL — one-bar execution assumption and event-only MTF confirmation; one OOS trade for the main Ichimoku variant.
- V2: FAIL — 1,859 trades, PF 0.9360, mean net return -0.0545%, MaxDD -21.32%; PBO unavailable.
- V3: FAIL — 1,721 trades, PF 0.9522, mean net return -0.0406%, MaxDD -18.47%; PBO unavailable. Relative improvement is insufficient; no positive edge.
- Diagnosis: D2_ASSUMPTION persists (trend-following state remains negative after cost); D5_REGIME (BTC regime alignment improves risk metrics modestly but does not produce positive expectancy); D4 is not used to lower the fixed acceptance threshold.
- Active: NONE — V1/V2/V3 exhausted.
- Handoff: Innovation Protocol; no V4. Honest Stop remains a valid final outcome if bounded innovation experiments fail.

## Mandatory Innovation Protocol

1. Data Expansion — add independently validated funding, OI and multi-venue spot/perpetual basis data where public endpoints and timestamps permit. Do not backfill missing history with synthetic values. Label short history PROXY/UNAVAILABLE.
2. Timeframe Shift — test 4H and 1D on the same frozen OHLCV window, with no parameter tuning and timestamp-safe higher-timeframe closes.
3. Simplicity Audit — already partially evidenced: EMA 50/200 PF 0.7757; Donchian 20 PF 0.8643. No threshold relaxation.
4. Regime Restriction — BTC EMA50/200 restriction was tested in V3 and failed the positive-expectancy gate.
5. Alternative Market — assess whether the result is specific to OKX USDT perpetuals by testing the same fixed nine assets on a second eligible public venue or spot reference. Venue differences must not be conflated with strategy edge.
6. Honest Stop — if the bounded experiments do not yield a preregistered OOS PASS, stop the strategy hypothesis and retain the lab/data infrastructure only.

Each innovation experiment is bounded to 14 days of research effort. These are innovation experiments, not a V4 strategy version. No production signals, order execution, or Stage 2 promotion.
