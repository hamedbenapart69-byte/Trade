# SLRP v1 — Context filters on analytical signals (pre-registered 2026-12-12, BEFORE any run)

Module: `cpp/include/cfss/analytical_context.hpp` (causal, prefix-invariant, tested). Features are NOT_CALIBRATED context, never actionable.

## Hypotheses (each falsifiable; thresholds fixed now, never tuned on OOS)
| ID | Rule (long / short mirror) | Hypothesis |
|---|---|---|
| F_RELVOL | relvol ≥ 1.5 on the signal bar | breakouts/structure shifts on above-median participation follow through more |
| F_TAKER | taker_z > 0 for long, < 0 for short | aggressive-flow agreement with the signal direction improves expectancy |
| F_MTF | daily trend (dtrend) == +1 long / −1 short | trading with the completed-daily trend improves expectancy |
| F_REGIME | atr_pct ≥ 0.20 | removing the lowest-volatility quintile removes dead-market whipsaws |
| F_FUND | fund_z ≤ 1.0 for long, ≥ −1.0 for short | not entering into a crowded funding side improves expectancy |
| F_ALL | F_MTF ∧ F_RELVOL ∧ F_REGIME | combination |

Signals whose required feature is unavailable (insufficient history / missing data) are REJECTED by the filter (fail-closed), never passed.

## Falsification
A filter "ADDS_VALUE" only if, on pooled walk-forward OOS, expectancy(filtered) − expectancy(unfiltered) has a bootstrap 95% CI > 0 AND n ≥ 30. Otherwise NO_MEASURABLE_VALUE / INSUFFICIENT_SAMPLE and it is reported as complexity without evidence.

## Multiple testing
Trials counted for DSR: 9 execution configs × 6 variants = 54 for every analytical set in this table. Official gates unchanged: WR>0.50, PF>1.40, PBO<0.40, DSR_Z>1.00. Costs, WF protocol, stops/targets as SLRP v1 (eval framework).

## Non-claims
Passing an individual filter would still need holdout confirmation on data not used here before any release decision.

## Addendum A (pre-registered 2026-12-12, before the run that includes it)
Two further variants, fixed now: **F_CONF** = at least 2 distinct signal families (CORE_STRUCTURE / CORE_CANDLE / PRICE_ACTION / CHART_PATTERN) emitted in the same direction within the last 12 bars including the signal bar (causal: only signals with idx ≤ current); **F_MTF_CONF** = F_MTF ∧ F_CONF. Hypothesis: independent-family confluence is the evidence-fusion core and improves expectancy. DSR trials become 9 configs × 9 variants = 81. Note: the OOS windows were already inspected for variants 1–7, so a positive result here still needs forward (unseen-data) confirmation.

## Addendum B (pre-registered before the run): liquidity pools
New family LIQUIDITY_POOL (`analytical_liquidity.hpp`: ≥2 swing highs/lows within 0.25·ATR14, unswept; sweep-and-reclaim at the close of the sweep bar; stop = sweep extreme; 9 tests incl. 2 mutants caught). Hypothesis: multi-touch pool sweeps mean-revert. Evaluated with the same 9 variants and the same gates. Because a fifth family is added, DSR for LIQUIDITY_POOL sets uses N = 9×9×5 = 405 trials. ALL_ANALYTICAL is unchanged (it does not include LIQUIDITY_POOL) to keep prior results comparable.
