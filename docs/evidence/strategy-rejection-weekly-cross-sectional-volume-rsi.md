# Strategy Rejection Record — Weekly Cross-Sectional Volume/RSI Momentum

**Disposition:** REJECTED — do not create V4  
**Evidence commit:** 340ea9a0d9ca39a8d5d69b297b9c68b3ae70cce0  
**GitHub Actions run:** 46154745469  
**Artifact:** 15267312714 — momentum-cash-futures-results  
**Research window:** 2020-01-06 through 2026-10-30  
**OOS design:** 6-month rolling history / 2-month test / 1-month step; 66 folds; 329 deduplicated OOS weeks

## 1. Hypothesis family

The tested family was a weekly, long-only, cross-sectional futures momentum ranker:

- Ranking score: 0.5 × cross-sectional z-score of Volume_Z20 + 0.5 × cross-sectional z-score of RSI14.
- Portfolio: equal-weight top two assets, 1x notional; otherwise cash.
- Regime: BTC close above SMA40, SMA50, or SMA60.
- V1 exit: 15% trailing stop or daily close below asset MA20.
- V2: add asset close above MA20 and rising MA20 confirmation.
- V3: add a 5-of-8 market breadth requirement.
- Signal is calculated from the prior Sunday; entry is next Monday open.
- Costs: 0.04% fee and 0.02% slippage per side; actual Binance USD-M funding events are included.

The research universe was a fixed set of eight tradable assets plus BTC as benchmark. Membership was not point-in-time and was not a production universe. The result is therefore exploratory and carries survivorship/selection limitations.

## 2. OOS evidence

| Variant | Win rate | Profit factor | Sharpe | Max drawdown | PBO | DSR Z | OOS invested weeks |
|---|---:|---:|---:|---:|---:|---:|---:|
| V1: 15% trail + MA20 exit | 42.05% | 1.149 | 0.267 | 64.50% | 0.343 | 0.702 | 176 |
| V2: asset MA20 confirmation | 42.98% | 1.182 | 0.259 | 60.45% | 0.729 | 0.692 | 114 |
| V3: 5-of-8 market breadth + BTC MA50 | 40.34% | 1.136 | 0.202 | 59.72% | 0.457 | 0.530 | 119 |

All three variants failed the governing research gate. V3 failed all six reported checks: OOS Win Rate, PF, Sharpe, MaxDD, PBO, and DSR Z.

The V3 candidate was invested in 119 of 329 OOS weeks; 66.57% of full-period weekly windows were cash. This is not a daily opportunity engine.

## 3. No-exit reference is not a candidate

The same research included a no-early-exit diagnostic reference:

- Win rate: 52.57%.
- PF: 1.932.
- Sharpe: 0.869.
- MaxDD: 62.62%.
- PBO: 0.400.
- DSR Z: 3.548.

It still fails the strict MaxDD limit, the strict PBO < 0.40 limit, and the Sharpe requirement. It is a diagnostic comparison only, not an approved strategy, not V4, and not permission to remove risk controls.

## 4. Specific diagnosis

- **D1 — Data:** The fixed eight-asset research membership is not point-in-time. The result cannot validate the production universe and may contain survivorship/selection bias.
- **D2 — Assumption:** The Volume_Z20 + RSI14 weekly cross-sectional momentum mechanism with a BTC moving-average regime did not show the required OOS predictive edge.
- **D3 — Implementation:** The artifact records prior-Sunday signal calculation, next-Monday-open entry, actual funding, and conservative stop sequencing. This artifact alone does not prove the implementation is defect-free; a separate source audit would be required to establish that.
- **D4 — Calibration / overfit:** V1/V2/V3 DSR Z values are all below 1.00. V2/V3 PBO exceed 0.40. All variants fail OOS Win Rate, PF, Sharpe, and MaxDD.
- **D5 — Regime:** Nearby BTC SMA variants and added asset-MA20 / breadth confirmation did not repair the risk-adjusted failure. Removing the risk exit still leaves excessive drawdown.
- **D6 — Expectations:** The strategy is weekly and frequently in cash. It cannot be treated as a daily signal generator; C10 daily reporting is a separate contract.

## 5. Binding disposition

This is one rejected hypothesis family. The following are not valid new versions:

- Replacing SMA40/50/60 with another nearby moving-average period.
- Changing the 5-of-8 breadth threshold.
- Changing top-two selection while retaining the same Volume_Z20/RSI14 weekly ranker.
- Retuning the 15% trailing stop or MA20 exit while retaining the same underlying mechanism.
- Renaming the same mechanism as a new factor model.

V1/V2/V3 are exhausted. The Innovation Protocol is required before any further work on this family. The next research candidate must have a materially different mechanism, a pre-registered numeric hypothesis, a specific falsification condition, and a documented novelty check against this record.

No signal from this family may be enabled. Preserve the result as a permanent rejection record.
