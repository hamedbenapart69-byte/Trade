# Innovation Protocol 5 — Alternative Market Report

**Classification:** RESEARCH_ONLY  
**Workflow:** 46405712868  
**Artifact:** 15372131073  
**Registration:** `innovation-alternative-market-v1`  
**Registration SHA-256:** `bc76559fc29bc76baf0535915f2e6732877bcddaaaed20cec26d03489e25389e`

## Scope and integrity

- Exact frozen universe: BTC, ETH, SOL, BNB, XRP, DOGE, ADA, LINK, AVAX.
- Exact comparison window: `1732950000000` to `1796022000000` UTC.
- Both datasets contain 17,520 1H bars per asset, 100% coverage, zero hourly gaps, zero invalid OHLC/volume rows.
- Perpetual market-data SHA-256 exactly matches V1 reference: `c2cfaa9282069345f561d02d6041c5583394e8dc1da32969b0fbd1d22b1740a5`.
- Spot market-data SHA-256: `08a8942d82cc1ab9cf8b58adacc8adf45af6192798f5a7cb18031bac8cf26b79`.
- Spot raw-payload SHA-256: `841f7624ff0f592b7d80f76b9d313c324d0ccb82ed4b262b9e530238e9704488`.
- Spot and perpetual are kept separate; spot volume is parsed in base/quote units, never as contracts.
- Strategy: unchanged 4H Ichimoku MTF + fully closed 1D context, long-only on both market types, 0.12% round-trip fixed comparability cost proxy, no funding, no parameter tuning.

## OOS results

| Metric | OKX Perpetual long-only | OKX Spot long-only |
|---|---:|---:|
| Closed OOS trades | 331 | 329 |
| Win rate | 42.5982% | 43.1611% |
| Profit factor | 1.2432 | 1.2678 |
| Mean net return / trade | 0.3242% | 0.3543% |
| Max drawdown | 8.0948% | 7.1090% |
| Sharpe | 0.8363 | 0.9164 |

## Gate result

- Innovation 5 core checks: PASS for both market types (trade count >=100, PF >=1.2, positive mean net return, MaxDD <=25%).
- Full research gate: `UNAVAILABLE_PBO` for both; PBO is required and was not computed.
- DSR: UNAVAILABLE.
- Brier/calibration: NOT_CALIBRATED / UNAVAILABLE; no calibrated probability forecast was produced.
- Relative comparison: spot minus perpetual PF = +0.0245754; mean net return delta = +0.0003011. This is descriptive only because no numeric materiality threshold was preregistered.
- Same OKX venue, different market type. This is not an independent exchange or provider confirmation.

## Production assessment

Both results fail the controlling V21.0/V21.1 production gates: win rate is below 50%, PF is below 1.4, DSR_Z is unavailable, and PBO is unavailable (required <0.4). Sharpe is also below 1.0. The research-core PASS cannot override those gates.

**Decision:** Honest Stop for the current Ichimoku MTF strategy family. No v4, no parameter tuning, no production promotion, no Stage 2 promotion, and no live signal enablement. A materially different research hypothesis may be preregistered separately; it is not an extension of this failed family.

Funding is not included in the perpetual comparison because a full historical funding series was unavailable in this experiment. The 0.12% spot cost is a fixed proxy, not a verified spot fee tier.
