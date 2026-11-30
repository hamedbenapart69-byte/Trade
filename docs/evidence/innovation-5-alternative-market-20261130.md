# Innovation Protocol 5 — Alternative Market (RESEARCH_ONLY)

**Workflow:** 46405712868  
**Artifact:** 15372131073  
**Artifact ZIP SHA-256:** \`edf3c8c2c8c43654eaf958a256305e4ab2807e97db3b9a6763f8dbf95494a434\`  
**Registration:** \`innovation-alternative-market-v1\`  
**Classification:** RESEARCH_ONLY  
**Status:** CORE METRICS PASS / FULL GATE UNAVAILABLE — PBO NOT COMPUTED  
**Stage 2 promotion:** NOT_ELIGIBLE_STAGE2_UNCHANGED

## Objective and hypothesis

Test the exact preregistered 4H Ichimoku multi-timeframe rule with 1D context on the same nine assets and exact 730-day window, comparing long-only OKX spot with long-only OKX USDT perpetuals. Long-only exposure is used for both market types; no spot shorting/borrow model is invented.

The experiment tests market-type robustness only. Both feeds come from OKX, so the spot sample is **not** an independent second provider and cannot satisfy Stage 2 provider federation.

## Fixed acceptance criteria

For each market type:
- At least 100 OOS trades.
- Profit factor >= 1.20.
- Mean net return per trade > 0.
- Maximum drawdown <= 25%.
- PBO < 0.50.

PBO is mandatory. An unavailable PBO cannot be treated as a pass. DSR and Brier are also reported as unavailable rather than fabricated.

## L1 — data and integrity

- Provider: OKX public spot and OKX public perpetual OHLCV.
- Universe: exact nine preregistered assets (BTC, ETH, SOL, BNB, XRP, DOGE, ADA, LINK, AVAX).
- Timeframe: 1H source, 4H strategy bars, 1D context.
- Exact window: \`start_ms=1732950000000\`, \`end_ms=1796022000000\` (730 days).
- Each of nine spot assets: 17,520 rows, 17,520 unique ordered timestamps, 100% coverage, zero hourly gaps, zero invalid OHLC/volume rows, zero wrong-instrument rows, zero out-of-window rows.
- Perpetual source quality: PASS; exact V1/V2/V3 market-data content hash matched.
- Spot source quality: PASS for all nine assets.
- Perpetual market-data SHA-256: \`c2cfaa9282069345f561d02d6041c5583394e8dc1da32969b0fbd1d22b1740a5\`.
- Spot market-data SHA-256: \`08a8942d82cc1ab9cf8b58adacc8adf45af6192798f5a7cb18031bac8cf26b79\`.
- Spot raw artifact SHA-256: \`841f7624ff0f592b7d80f76b9d313c324d0ccb82ed4b262b9e530238e9704488\`.
- Spot hash was frozen after quality validation and before strategy evaluation.

## L2 — fixed strategy and execution assumptions

- Ichimoku constants: 9/26/52; ATR 14.
- Stop: 1.5 ATR. Target: 2.25 ATR.
- 4H base bars; 1D context only after the actual daily candle close.
- Entry: next 4H open after the prior closed 4H state and closed 1D context confirm bullish state.
- Exit: neutral state, ATR stop, ATR target, or OOS window end.
- Same-bar stop/target collision: STOP_FIRST.
- Fixed portfolio sizing: 1/9 notional per asset slot; no leverage.
- Fee + slippage: 0.12% round-trip fixed proxy for both market types; not verified spot execution cost.
- Funding: not included. Perpetual result is not fully net of carry.
- Walk-forward: 6m context / 2m test / 1m step; overlapping timestamps use latest-fold ownership.
- No parameter tuning was performed.

## OOS results

| Metric | OKX perpetual, long-only | OKX spot, long-only |
|---|---:|---:|
| OOS trades | 331 | 329 |
| Win rate | 42.60% | 43.16% |
| Profit factor | 1.2432 | 1.2678 |
| Mean net return / trade | +0.3242% | +0.3543% |
| Maximum drawdown | -8.09% | -7.11% |
| Sharpe | 0.8363 | 0.9164 |
| PBO | UNAVAILABLE | UNAVAILABLE |
| DSR | UNAVAILABLE | UNAVAILABLE |
| Brier | UNAVAILABLE | UNAVAILABLE |

Descriptive spot-minus-perpetual differences:
- PF: +0.0246.
- Mean net return per trade: +0.0301 percentage points.
- The comparison is descriptive; no significance claim is made.

## Gate result

- Minimum trade count: PASS for both.
- PF >= 1.20: PASS for both.
- Positive mean net return: PASS for both.
- MaxDD <= 25%: PASS for both.
- PBO < 0.50: UNAVAILABLE for both.
- **Full acceptance: NOT PASSED.** The required PBO estimate is not implemented/validated; the gate therefore remains unavailable, not passed.

## Diagnosis

- **D1 — Statistical evidence:** no valid PBO/CSCV estimate is available. This prevents full acceptance even though all core return/risk checks pass.
- **D2 — Scope:** spot and perpetual are different market types but share the same OKX provider. This experiment cannot establish provider independence or clear the Stage 2 two-provider requirement.
- **D4 — Costs:** the fixed 0.12% round-trip cost is a proxy; spot-specific fee/slippage and perpetual funding are not included. Results are not fully cost-complete.
- **D6 — Expectations:** a higher PF and lower drawdown on spot are descriptive differences, not evidence of statistically significant superiority.

## Five-question self-critique

1. Future data used? **No** — 4H/1D features are only available after their completed closes; the full research-only test suite passed.
2. Parameters tuned on test? **No** — constants and thresholds were preregistered and unchanged.
3. Costs included? **Partially** — fixed 0.12% round-trip proxy; funding and actual spot execution costs remain unavailable.
4. No-signal case? **Yes** — the research output remains non-actionable; no production signal is generated.
5. Weakest assumption? **The cost proxy and unavailable PBO**; without these, no full performance pass is justified.

## SLRP decision and handoff

- Innovation Protocol 5: **COMPLETE as a bounded research experiment**.
- Strategy performance gate: **UNAVAILABLE / NOT PASSED** because PBO is missing.
- Stage 2 provider federation: **UNCHANGED / FAIL**; same-provider spot is not a second independent source.
- No V4 strategy version is created.
- No production signals, account access, exchange keys, or order execution.
- Handoff: Innovation Protocol 6 — Honest Stop assessment. Do not relax thresholds or infer a PBO pass. Preserve the research/data infrastructure and the 4H long-only candidate as research-only pending a valid, preregistered statistical overfitting analysis and complete cost model.

## Superseding CSCV PBO revalidation — 2026-11-30T11:24:13Z

This section supersedes the earlier statement above that PBO was unavailable. The prior report was produced before the corrected PBO registration/data lock was replayed. The experiment was rerun against the immutable, quality-validated source artifacts without refetching or changing strategy rules.

- Workflow run: `46408777030`
- Artifact: `15372718509` (`research-only-okx-spot-alternative-market`)
- Downloaded artifact ZIP SHA-256: `0025b6e9887f9105f2429fe1ed55b5f8ec1c7e0ba204adca5bcbf1d8d275028f`
- PBO registration: `pbo-cscv-v1.1`
- Exact window: `1732950000000` to `1796022000000`
- Perpetual market-data SHA-256: `c2cfaa9282069345f561d02d6041c5583394e8dc1da32969b0fbd1d22b1740a5`
- Spot market-data SHA-256: `4fcfcce3af45910205612b6c5d99c789339e97c1bdf63cea354c65668b8717d5`
- Hashes matched the preregistered PBO source lock; PBO was computed after quality checks and before strategy evaluation.

### Corrected PBO and gate results

| Market | OOS trades | Win rate | PF | Mean net/trade | MaxDD | Sharpe | PBO | Research gate |
|---|---:|---:|---:|---:|---:|---:|---:|---|
| OKX perpetual, long-only | 331 | 42.60% | 1.2432 | +0.3242% | -8.09% | 0.8363 | 0.1548 | PASS_RESEARCH_ONLY |
| OKX spot, long-only | 329 | 43.16% | 1.2678 | +0.3543% | -7.11% | 0.9164 | 0.1310 | PASS_RESEARCH_ONLY |

Both PBO calculations used 12 equal contiguous blocks, all 924 six-of-twelve CSCV splits, and the six candidates explicitly listed in `pbo-cscv-v1.1.json`. The PBO gate is `PBO < 0.50`; both results pass. The deterministic PBO implementation and tests are included in the successful workflow run.

### Interpretation and boundaries

- The registered Innovation 5 performance gate now **PASSes for both market types as RESEARCH_ONLY**: minimum trade count, PF, positive mean net return, MaxDD and PBO all passed.
- In this PBO-only replay, DSR had not yet been computed. It was subsequently computed under `dsr-cscv-v1.0` in workflow `46424764101`; see the superseding DSR section below. Brier remains `UNAVAILABLE_NOT_CALIBRATED`.
- The candidate family is limited to the six pre-registered 4H long-only strategies. The PBO estimate does not cover all prior 1H, short, regime or other exploratory trials; it must not be presented as a global project-wide PBO.
- The 0.12% round-trip cost remains a fixed proxy; actual spot execution costs and perpetual funding are not included.
- Spot and perpetual data both originate from OKX. This result **does not** prove independent provider/venue robustness and does not satisfy Stage 2's two-market-wide-provider requirement.
- No production signal is enabled, no strategy is promoted, and no order is placed.

**Updated decision at PBO-only replay:** The registered Innovation 5 performance gate passed for both markets, but this was not yet a full statistical assessment. The subsequent DSR diagnostic below materially qualifies the candidate. Stage 2 provider federation remains FAIL/unchanged.
## Superseding DSR diagnostic — 2026-11-30T13:05:53Z

The preregistered family-local DSR was computed on the same immutable spot/perpetual source artifacts and six-candidate Innovation 5 family. No strategy or parameter changes were made. The DSR is a supplementary statistical diagnostic and was explicitly registered not to alter the existing Innovation 5 performance gate.

- Workflow run: `46424764101`
- Artifact: `15381535038` (`research-only-okx-spot-alternative-market`)
- Downloaded ZIP SHA-256: `f3bd1c541c7c11f69dcbb34dc7763d16fa34dbe3de8a875c45cd7e03a57ac3d9`
- DSR registration: `dsr-cscv-v1.0`
- DSR registration file SHA-256: `6198a3408b09ca1b35aae1f8edb8880c81140ba4c5f59de7850ffbcd375a91b7`

| Market | DSR Z | DSR probability | 95% diagnostic threshold | Result |
|---|---:|---:|---:|---|
| OKX perpetual, long-only | -0.3526 | 0.3622 | 0.95 | BELOW_95PCT |
| OKX spot, long-only | -0.3106 | 0.3781 | 0.95 | BELOW_95PCT |

Additional diagnostics:
- OOS sample size: 3,282 aligned 4H portfolio-return observations for each market.
- Expected maximum annualized Sharpe under the registered six-trial approximation: 1.1277 perpetual; 1.1732 spot.
- Observed annualized Sharpe: 0.8363 perpetual; 0.9164 spot.
- Non-excess return kurtosis: 80.83 perpetual; 78.46 spot, indicating highly heavy-tailed return distributions under the chosen moment estimator.
- Mean pairwise candidate-return correlation: 0.3630 perpetual; 0.3560 spot. No correlation adjustment was applied; N=6 was treated as independent trials exactly as preregistered.

### Interpretation

- The earlier Innovation 5 acceptance gate still **PASSes as registered** for PF, positive mean net return, MaxDD, minimum trade count and PBO.
- The supplementary DSR diagnostic is **below the preregistered 95% significance threshold in both markets**. The observed Sharpe does not exceed the estimated family-local expected-maximum Sharpe with 95% confidence.
- This DSR is family-local to six Innovation 5 candidates; it excludes earlier V1/V2/V3 and other exploratory trials. It is not a project-global DSR.
- The positive mean and PF do not establish a statistically significant edge after the registered deflation adjustment. The very high kurtosis and limited candidate family are material limitations.
- Brier remains `UNAVAILABLE_NOT_CALIBRATED`; funding remains `UNAVAILABLE_NOT_INCLUDED`; round-trip cost remains a fixed proxy.

**Final Innovation 5 decision:** retain the 4H long-only candidate as `RESEARCH_ONLY` for audit and possible future study, but do not promote it to production, shadow trading or an active signal generator. The registered performance gate pass is not a production acceptance. V3 failed, Innovation 5 has a weak family-local DSR, and Stage 2 provider federation is still independently pending.