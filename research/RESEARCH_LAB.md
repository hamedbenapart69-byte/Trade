# CFSS Quant Research Lab — RESEARCH_ONLY

This lane is independent of the Stage 2 market-wide provider-federation gate. It uses public OKX perpetual OHLCV for the exact nine preregistered instruments. It cannot mark Stage 2 PASS, enable production engines, or send production trading signals.

## Separation of gates

- **Stage 2 production/data federation:** unchanged. It requires at least two independent, fresh, eligible market-wide reference providers, exact nine-asset matching, field-level provenance, and L1/L2/L3 acceptance.
- **Research lane:** immutable preregistration, real OKX public OHLCV, exact-universe data-quality PASS, and versioned research artifacts. OKX research access does not imply production eligibility or user-jurisdiction eligibility.
- No exchange trading account, trading API key, or order endpoint is used. All trading decisions remain manual.

## Data contract

- Universe: BTC, ETH, SOL, BNB, XRP, DOGE, ADA, LINK, AVAX — all -USDT-SWAP.
- Timeframe: 1H; 730 calendar days.
- OKX candle timestamps are OPEN timestamps. Feature decisions are indexed at candle CLOSE.
- 4H and 1D context is forward-filled only after the higher-timeframe candle has fully closed.
- Data quality requires the exact nine assets, unique ordered hourly timestamps, valid OHLC/quote-volume, at least 95% coverage, and recent data. The V1 source artifact achieved 100% coverage, zero gaps, and zero invalid rows for all nine assets.

The fetcher uses OKX public /api/v5/market/candles and /api/v5/market/history-candles. Nine assets are fetched with bounded parallelism and a shared global request-start limiter (8.3 requests/second ceiling) to overlap network latency without exceeding the conservative public endpoint rate budget. Official documentation: https://www.okx.com/docs-v5/en/.

## V1 — one-bar breakout/forward-return proxy

V1 was preregistered as ichimoku-mtf-v1, with fixed Ichimoku constants (9/26/52), ATR 14, stop 1.5 ATR, target 2.25 ATR, and three tunable parameters (168-bar relative strength, 20-bar volume lookback, 1.2 volume ratio). It entered at the next bar open and forced every observation to a one-bar maximum hold. Round-trip costs were 0.12%; funding was unavailable.

Source evidence:
- Workflow run: 46374974086
- Artifact: 15355634732
- Raw artifact SHA256: 9aa10dcd0a77d356bfb8a3ac9ff6fc8180a1e48198db6e07399837b938598fbd
- Market-data content SHA256 (excludes retrieval timestamp): c2cfaa9282069345f561d02d6041c5583394e8dc1da32969b0fbd1d22b1740a5
- 17,520 1H candles per instrument × 9 instruments; 19 walk-forward folds.

V1 diagnosis — FAIL:
- **D2 Assumption:** one-bar holding does not represent the intended holding horizon of trend/state strategies.
- **D3 Implementation:** 4H/1D confirmation used crossover events rather than persistent trend states; only one OOS Ichimoku trade resulted.
- **D3 Implementation:** the purported Buy & Hold baseline was actually repeated one-hour long entries, not a true buy-and-hold lifecycle.
- **D4 Threshold:** the volume-filtered MTF variant produced zero OOS trades.

Observed one-bar proxy metrics (not production or strategy-performance claims):
| V1 variant | OOS observations/trades | Win rate | Profit factor | Mean net return |
|---|---:|---:|---:|---:|
| Ichimoku MTF breakout | 1 | 0.00% | 0.000 | -0.6048% |
| Ichimoku MTF + volume | 0 | UNAVAILABLE | UNAVAILABLE | UNAVAILABLE |
| Cross-sectional RS | 65,880 | 41.20% | 0.762 | -0.0645% |
| EMA 50/200 | 118,584 | 38.19% | 0.594 | -0.1207% |
| Donchian 20 | 10,416 | 38.05% | 0.723 | -0.1030% |
| Hourly long-only proxy | 118,584 | 38.28% | 0.580 | -0.1260% |

V1's drawdown and Sharpe calculations were not considered Gate-grade: the one-bar execution model repeatedly re-entered persistent states and did not model true holding lifecycles. The hourly long-only proxy is explicitly not a Buy & Hold baseline.

## V2 — stateful positions and horizon-correct baselines

V2 was created only after the V1 failure evidence. Indicator parameters are unchanged; the assumptions and execution model change.

- Ichimoku MTF state is persistent across 1H/4H/1D. Entry is at the next 1H open after the prior closed bar confirms the state.
- The volume ratio is an entry gate; it does not force an existing position to exit when volume contracts.
- EMA 50/200 and cross-sectional RS are stateful; Donchian state persists until an opposite breakout.
- Buy & Hold is now implemented as an unbracketed long-only position entered at the next 1H open and held until the end of each 2m OOS test window. It ignores ATR stops/targets and state exits. The first V2 run exposed that the previous baseline incorrectly used ATR brackets; that run is retained as diagnostic evidence, not accepted as a valid baseline comparison.
- Exit on neutral/opposite state, ATR stop (1.5×), ATR target (2.25×), or forced test-window end. Gap-aware fills; if stop and target are both touched within one candle, stop is assumed first.
- Fixed portfolio sizing: 1/9 notional per asset slot; unused slots remain cash; no leverage.
- Fees + slippage: 0.12% round trip. Funding remains UNAVAILABLE_NOT_INCLUDED.
- Walk-forward: 6m context / 2m test / 1m step. Each fold scores only its unique OOS ownership interval up to the next fold's test start; the final fold scores its full 2m window. This implements LATEST_FOLD_WINS without duplicate OOS bars or trade lifecycles. Sharpe is computed only when the complete hourly OOS grid exists.
- V2 fetches the exact same start_ms/end_ms window as V1, then freezes both the raw artifact hash and the market-data content hash after quality validation and before strategy evaluation. The content hash excludes retrieval-time metadata and covers provider, bar, date range and all instrument candles. The report states whether it exactly matches the V1 reference hash; any difference remains visible and is not silently substituted.

V2 performance gate remains strict: at least 100 OOS trades, PF ≥ 1.2, MaxDD ≤ 25%, PBO < 0.5. DSR, PBO and Brier remain explicitly UNAVAILABLE until independently implemented and validated; therefore no performance gate can pass by omission.

## Commands

V1:
1. python -m research.lab.cli preregister --version v1
2. python -m research.lab.cli fetch --days 730
3. python -m research.lab.cli run

V2:
1. python -m research.lab.cli preregister --version v2
2. python -m research.lab.cli fetch --start-ms 1732950000000 --end-ms 1796022000000
3. python -m research.lab.cli run --data research/data/okx-nine-asset-1h.json --registration research/evidence/preregistration-ichimoku-v2.json

All artifacts are RESEARCH_ONLY. No research result can promote Stage 2 or production engines.


## Current execution checkpoint — 2026-11-30

- V1 is a measured FAIL, not a Stage 2 result. Diagnosis: D2 one-bar holding assumption; D3 event-only 4H/1D confirmation and incorrect Buy & Hold lifecycle; D4 volume filter eliminated all OOS entries.
- V2 changes the holding/signal-state assumptions without tuning the indicator parameters. Deterministic tests cover persistent state, next-bar execution, ATR stop/target, state exits, volume entry gating, OOS-only evaluation, full cross-sectional timestamps and immutable registration.
- Corrected V2 workflow run 46405721184 / artifact 15372381210 completed on the exact V1 comparison window. The data content hash matches V1 exactly; the run uses the 100-row documented history-candles limit and unique latest-fold OOS ownership. Its corrected SLRP is docs/evidence/research-lab-v2-slpr-20261130.md.
- The V2 comparison lock is exact: start_ms=1732950000000, end_ms=1796022000000, 17,520 hourly candles per asset, 9 assets. The market-data content hash excludes retrieved_at_utc; the raw artifact hash still includes metadata and is recorded separately.
- The current research lane remains RESEARCH_ONLY and cannot change Stage 2, Stage 1 or production strategy admission.


## V2 baseline defect and correction — 2026-11-30

The first completed stateful V2 report (workflow 46379032971) showed \`BUY_AND_HOLD_TRUE\` with mean holding time of only 7.8 hours. Inspection of \`evaluate_stateful\` showed the baseline was still subject to ATR stop/target exits, so it was not Buy & Hold. This is a D3 implementation defect. The baseline now uses \`hold_to_test_end=True\`: it enters at the next 1H open, ignores ATR brackets and signal-state exits, and closes only at the 2m OOS test-window end. A deterministic regression test uses wide intrabar highs/lows that would trigger ATR brackets in ordinary strategies and asserts all baseline trades exit only at \`TEST_WINDOW_END\`.


## Verified V2 outcome and V3 handoff — corrected run (2026-11-30)

Corrected V2 workflow 46405721184 completed successfully; artifact 15372381210. Data quality PASS: nine instruments, 17,520 hourly bars each, 100% coverage, zero gaps/duplicates/invalid rows. The market-data content SHA256 exactly matched the V1 reference: c2cfaa9282069345f561d02d6041c5583394e8dc1da32969b0fbd1d22b1740a5.

The corrected main V2 Ichimoku stateful strategy failed the preregistered PF >=1.2 gate: 1,858 OOS trades, 39.40% win rate, PF 0.9493, mean net return -0.0427% per trade, MaxDD -21.59%, Sharpe -0.4131. The volume-gated variant was worse (1,407 trades, PF 0.8986, mean net return -0.0921%, MaxDD -22.38%). Cross-sectional RS, EMA50/200, Donchian20 and true Buy & Hold also failed core gates. PBO, DSR and Brier are UNAVAILABLE; funding was not included.

Corrected V2 diagnosis: D2_ASSUMPTION (trend alignment alone was not a sufficient edge hypothesis) and D5_REGIME (main Ichimoku PF below 1.0 in 12/17 unique OOS folds; positive mean trade return in 5/17). The earlier overlapping-fold accounting and Buy & Hold lifecycle defects were repaired before this accepted V2 run. This does not prove that a BTC regime filter will succeed.

V3 is preregistered as ichimoku-mtf-v3-btc-regime and its evidence has been refreshed to use corrected V2 run 46405721184 / artifact 15372381210. It allows long MTF Ichimoku state only when closed BTC 1H EMA50 > EMA200, and short only when EMA50 < EMA200; TRANSITION means no position. No new tunable parameters are added. The corrected V3 workflow is queued/running; results remain RESEARCH_ONLY and cannot promote Stage 2.

Full corrected V2 SLRP evidence: docs/evidence/research-lab-v2-slpr-20261130.md.


## Prior V3 outcome — superseded baseline (2026-11-30)

Prior V3 workflow 46383887184 / artifact 15360267096 used the earlier V2 baseline and is retained only for provenance. Its V2 baseline metrics are superseded by corrected V2 run 46405721184. A new V3 run is registered and queued against the corrected diagnosis; do not use the prior V3 comparison for final acceptance. The prior run did verify the exact market-data content hash against V1. All nine instruments had 17,520 bars, 100% coverage, zero gaps and zero invalid rows.

BTC-regime-restricted Ichimoku MTF: 1,721 OOS trades, 38.99% win rate, PF 0.9522, mean net return -0.0406%/trade, MaxDD -18.47%, Sharpe -0.2461. The unfiltered V2 baseline on the same exact data: 1,859 trades, 39.11% win rate, PF 0.9360, mean net return -0.0545%/trade, MaxDD -21.32%, Sharpe -0.3980. V3 improved relative metrics but remains negative expectancy and below PF 1.2. DSR/PBO/Brier remain unavailable; funding is not included. V3 therefore FAILS its preregistered performance gate.

V3 hypothesis H3 passed the targeted future-data mutation test for BTC regime leakage. H1 failed because net mean return remained negative despite relative improvement; H2 received partial support only (drawdown improved but does not prove edge). Diagnosis: D2_ASSUMPTION persists; D5_REGIME explains only partial improvement. No V4 is allowed.

Mandatory Innovation Protocol is now active: Data Expansion, Timeframe Shift, Simplicity Audit, Regime Restriction (V3 already tested and failed), Alternative Market, Honest Stop. Each bounded to 14 days. These are innovation experiments, not new SLRP versions. Full report: docs/evidence/research-lab-v3-slpr-20261130.md.


## Innovation Protocol 1 — Data Expansion (2026-11-30)

A live OKX public-data fetch succeeded for 30 days (2026-10-31 08:00 UTC to 2026-11-30 08:00 UTC) across all nine approved USDT swaps. Funding history: 90 rows per instrument (810 total), with all realizedRate values present and an observed 8-hour interval in this sample. Open interest: 720 one-hour rows per instrument (6,480 total), 100% coverage, zero hourly gaps, zero duplicates/invalid rows, and provider-supplied OI USD in all rows. Latest OI timestamp age was 1.885 hours. The quality gate printed PASS for all nine instruments.

Raw artifact SHA256: d31ecd91ea6bd56b0983b8c2df21afddbcf6dd10922ebdedadad0c5ff33c7e01. Content SHA256: 0f93ae131fdd29bd37ed48caaf8c1d6eaa1042e29ee335ab5f8391293ae73154. Initial fetch run 46385408061 / artifact 15359953460; verified rerun 46385622723 / artifact 15360826207 completed successfully and uploaded the machine-readable quality report. The initial evidence-directory error was repaired. Evidence: docs/evidence/innovation-1-data-expansion-20261130.md.

Descriptive result only: OKX venue OI USD fell between 17.84% and 48.58% across these nine instruments over the 30-day window; this is not a global OI estimate and is not a strategy edge claim. Funding statistics are descriptive, not predictive. This completes Innovation Protocol 1 data acquisition/quality acceptance, not predictive utility.

Next: Innovation Protocol 2 — Timeframe Shift (4H and 1D) with no parameter tuning, fixed nine-asset universe and closed-bar alignment. V1/V2/V3 remain exhausted; no V4.


## Innovation Protocol 3 — Simplicity Audit (2026-11-30)

The corrected V2 locked OOS baselines were reviewed without retuning: EMA50/200 PF 0.7639, Donchian20 PF 0.8638, cross-sectional RS PF 0.7660, and true Buy & Hold PF 0.6944. All had negative mean net return and none reached PF 1.0. RSI was not present in the verified V2 artifact and is therefore UNAVAILABLE, not inferred. The simplicity audit is complete with no viable simpler strategy candidate. Full evidence: docs/evidence/innovation-3-simplicity-audit-20261130.md.


## Innovation Protocol 2 — Timeframe Shift (2026-11-30)

The fixed-parameter 4H/1D experiment completed successfully on the immutable V2 OHLCV dataset (workflow 46387238001, artifact 15361261486). Resampling quality PASS: 4,379 complete 4H bars and 729 complete 1D bars per asset, no gaps/duplicates; partial bars dropped; closed higher-timeframe context and future-candle mutation tests passed.

OOS: 4H MTF+1D context — 995 trades, 40.50% win, PF 1.1457, mean net +0.2225%/trade, MaxDD -23.85%, Sharpe +0.6802; positive mean in 11/17 folds. 1D MTF+168H context — 165 trades, 36.97% win, PF 0.8967, mean net -0.4000%, MaxDD -24.60%, Sharpe +0.1213. 1H V2 reference remained PF 0.9360 and negative mean. 4H is the strongest research candidate, but it fails the fixed PF >=1.2 gate and PBO remains UNAVAILABLE. 1D fails PF and mean-return gates. Overall Innovation Protocol 2: COMPLETE, no pass, no V4. Full evidence: docs/evidence/innovation-2-timeframe-shift-20261130.md.

Innovation Protocol 5 was subsequently completed using the preregistered OKX spot reference. It is same-venue market-type robustness only; it does not count as a second independent provider. Proceed to Honest Stop for this Ichimoku family, then start any materially different strategy only under a separate preregistration.


## Innovation Protocol 5 — Alternative Market (RESEARCH_ONLY)

Workflow 46405712868; artifact 15372131073. The exact nine-asset, 730-day spot sample passed quality for all nine instruments: 17,520 rows/asset, 100% coverage, zero gaps, zero invalid rows. The perpetual sample matched the locked V1/V2/V3 market-data content hash. Spot content hash: \`08a8942d82cc1ab9cf8b58adacc8adf45af6192798f5a7cb18031bac8cf26b79\`.

The preregistered 4H Ichimoku MTF + 1D context long-only rule was evaluated with unchanged 9/26/52, ATR14, 1.5 ATR stop, 2.25 ATR target, 1/9 notional slots, and 0.12% round-trip cost proxy.

| Metric | OKX perpetual long-only | OKX spot long-only |
|---|---:|---:|
| OOS trades | 331 | 329 |
| Win rate | 42.60% | 43.16% |
| PF | 1.2432 | 1.2678 |
| Mean net return/trade | +0.3242% | +0.3543% |
| MaxDD | -8.09% | -7.11% |
| Sharpe | 0.8363 | 0.9164 |

All core count/PF/mean-return/MaxDD checks passed for both. PBO is \`UNAVAILABLE_NOT_COMPUTED\`; DSR and Brier are also unavailable. The full gate therefore did not pass. No funding was included, and the spot fee/slippage is a proxy. Both datasets come from OKX; this is market-type robustness, not independent provider evidence and does not satisfy Stage 2. See \`docs/evidence/innovation-5-alternative-market-20261130.md\` for the full SLRP record. No V4 strategy or production signal is created.
