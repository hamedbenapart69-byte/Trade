# Innovation 5 — Alternative Market Evidence

- Classification: `RESEARCH_ONLY`
- Workflow run: `46405712868`
- Artifact ID: `15372131073`
- Preregistration: `innovation-alternative-market-v1`
- Universe: nine registered USDT assets
- Historical window: `1732950000000` to `1796022000000`
- Perpetual market-data SHA256: `c2cfaa9282069345f561d02d6041c5583394e8dc1da32969b0fbd1d22b1740a5`
- Spot market-data SHA256: `08a8942d82cc1ab9cf8b58adacc8adf45af6192798f5a7cb18031bac8cf26b79`
- Data quality: PASS for both spot and perpetual; exact perpetual comparison reference: PASS.

## OOS results

| Metric | OKX perpetual long-only | OKX spot long-only |
|---|---:|---:|
| OOS trades | 331 | 329 |
| Win rate | 42.60% | 43.16% |
| Profit factor | 1.2432 | 1.2678 |
| Mean net return / trade | +0.3242% | +0.3543% |
| Maximum drawdown | 8.09% | 7.11% |
| Sharpe | 0.8363 | 0.9164 |
| Mean holding time | 18.44h | 18.48h |

## Gate interpretation

The four computable core checks passed for both market types: at least 100 trades, PF >= 1.2, positive mean net return, and absolute MaxDD <= 25%.

**Full acceptance is not PASS.** PBO is required but remains `UNAVAILABLE_NOT_COMPUTED`; therefore both full gates are `UNAVAILABLE_PBO`. DSR is also unavailable, and Brier is unavailable because no calibrated probability model exists.

## Material limitations

1. This compares spot and perpetual markets on the same OKX venue; it is not a second independent provider and cannot satisfy Stage 2 federation.
2. Both market types use the same fixed 0.12% round-trip fee/slippage proxy. Actual spot fees were not verified.
3. Perpetual funding was unavailable and not included.
4. Mean holding time is about 18.5 hours, so this is not evidence of multi-day swing holding.
5. No leverage, margin, liquidation, borrow or short-selling model is included.
6. No production promotion, production signal or order execution is authorized by this result.

## Decision

Innovation 5 has a promising positive OOS core-metric result on both spot and perpetual under the preregistered fixed rule. It is **not a full statistical PASS** until PBO is independently implemented and validated, and funding/spot execution costs are addressed. Keep the strategy in RESEARCH_ONLY; do not promote it to Stage 2 or production.
