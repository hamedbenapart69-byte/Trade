# V21 Completion Plan — Analytical Core First

**Plan date:** 2026-12-06  
**Parent authority:** V21.0 Master Source, V21.0 Execution Protocol Addendum, V21.1 Data & Universe Addendum  
**Implementation branch:** `research/analytical-core-v02-price-action-patterns-20261206`  
**Execution mode:** Owner-authorized autonomous engineering; preserve branch protection and all V21 gates

This plan is subordinate to the binding source documents. It is an execution map, not a replacement specification.

## Goal

Deliver a reliable, exchange-independent, C++20 market-intelligence system that produces a complete nine-asset C10 report and only emits actionable manual-trade candidates after independent OOS validation, calibration, risk qualification, and release approval.

The highest-priority engineering component is a causal analytical core. The core describes market conditions and evidence; independent strategy modules decide whether a hypothesis has predictive value.

## Non-negotiable invariants

- Zero-cost production dependencies only.
- Public market data only; no exchange account connection, private trading keys, or order execution.
- C++20 production path; Python may remain research/validation-only.
- Exactly nine frozen canonical assets after the objective selection gate.
- No fixed exchange-priority chain; field-level capability and quality routing.
- Every field carries provider, instrument scope, timestamps, units, coverage, provenance, and REAL / PROXY / UNAVAILABLE classification.
- Exactly one valid C10 state per asset on every completed scan.
- A no-signal day is a successful report if all nine rows are complete and truthful.
- No look-ahead, leakage, survivorship concealment, repainting, synthetic data, silent forward-fill, or test-set threshold tuning.
- No strategy activation before its applicable OOS, DSR, PBO, cost, drawdown, calibration, and risk gates pass.
- Telegram is the user-facing channel; trade execution remains manual.

## Current reality-based blockers

1. **Universe freeze is not complete.** The nine names in the current config are a candidate seed, not a proven final universe. The current research screen reports market-wide liquidity and stable spot-volume criteria as unavailable. A dated snapshot, fixed ranking/exclusion rules, source hashes, and approval reference are required.
2. **Reference-price federation is not equivalent to liquidity federation.** CoinPaprika and Coin Metrics currently provide a live reference-price comparison path. This does not prove independent spot-volume or market-cap history.
3. **Provider integration must be validated through the actual L1 pipeline.** A standalone provider probe is insufficient; the real market pipeline must demonstrate qualified routing, exact field scope, and failure behavior.
4. **Analytical Core v0.2 is research-only.** It has synthetic tests and a live BTC/ETH sample, but flags/pennants, full candle catalogue, MTF, derivatives context, C10 consumption, and OOS incremental-value studies remain pending.
5. **No strategy is currently qualified.** The existing market-breadth momentum candidate is blocked and must not be revived by parameter changes or renaming.
6. **L3 must be proven on the protected production branch.** PR runs that skip Telegram do not prove delivery. The complete nine-asset report must be delivered, including on no-signal days.

## Workstream A — Data federation and universe freeze

### A1. Complete actual L1 integration
- [ ] Keep the reference-provider qualification fix in the provider branches.
- [ ] Validate the real C++ L1 pipeline, not only the standalone probe.
- [ ] Require two live non-exchange reference providers for overlapping reference fields.
- [ ] Preserve `underlying_constituent_overlap = NOT_VERIFIED` and `statistical_independence = NOT_CLAIMED` until independently evidenced.
- [ ] Add failure-injection coverage for timeout, 429, 5xx, malformed response, stale response, pagination failure, and provider outage.
- [ ] Verify provider outage isolation: unrelated assets and adapters continue; dependent fields become degraded/unavailable.

### A2. Add market-wide liquidity and spot-volume evidence
- [ ] Evaluate CoinPaprika daily volume/market-cap fields under its personal-use and attribution restrictions.
- [ ] Evaluate CoinMarketCap Basic free API as an optional server-side aggregator. The API key, if required, must be stored only as a GitHub Actions secret.
- [ ] Probe Coin Metrics Community `VolumeUSD` / market-cap metrics before declaring them available; do not assume the reference-price endpoint implies volume access.
- [ ] Record exact free endpoint entitlement, quota, freshness, historical depth, terms, attribution, and observed GitHub Actions reachability.
- [ ] If no qualified second source exists, keep spot-volume consensus `UNAVAILABLE` and do not freeze the universe.

### A3. Freeze exactly nine assets
- [ ] Pre-register fixed selection, ranking, exclusion, and tie-break rules before examining strategy returns.
- [ ] Evaluate BTC plus the eight candidate slots against liquidity, stable spot volume, derivative compatibility, 2y OHLCV continuity, funding/OI coverage, listing age, delisting/survivorship evidence, volatility/regime representation, correlation redundancy, and provider reachability.
- [ ] Use point-in-time membership for historical tests where available; disclose limitations where not.
- [ ] Produce a versioned universe manifest with exact canonical IDs, selection timestamp, source snapshot hashes, rules version, exclusions, and approval reference.
- [ ] Update C++ validation to accept a verified freeze only when every required manifest field and hash is valid. Keep the current fail-closed `NOT_VERIFIED` state until then.

### A4. L1 acceptance
- Exactly nine assets, all accounted for.
- Two live independent market-wide reference sources for overlapping fields.
- Market-wide liquidity/spot-volume evidence from qualified sources.
- No exchange is mandatory for market-wide reference prices or metadata.
- Venue-specific derivatives retain exact scope.
- Critical fields have qualified routes or explicit UNAVAILABLE status.
- Provider outage and fallback-equivalence tests pass.
- No paid/trial-only dependency.

## Workstream B — Advanced Analytical Core

### B1. Stabilize v0.2
- [x] Causal market-structure core with confirmed pivots, HH/HL/LH/LL/EQH/EQL, BOS/CHoCH.
- [x] Initial context-aware candlestick patterns and descriptive regime.
- [x] Price-action events: sweep/reclaim, breakout, retest, failed breakout, acceptance, impulse.
- [x] Chart geometry: double top/bottom, H&S/inverse, triangles, rising/falling wedges.
- [x] Correlation-aware evidence grouping.
- [x] Immutable input fingerprint and recent-output window.
- [x] Real BTCUSDT and ETHUSDT sample path; outputs remain NOT_CALIBRATED and non-actionable.
- [ ] Full strict build, CTest, positive/negative schema validation on final v0.2 head.
- [ ] Verify the live sample artifact and preserve only derived evidence, not raw OHLCV.

### B2. Complete pattern and candle coverage
- [ ] Add flags and pennants only with explicit impulse/consolidation geometry, causal confirmation, invalidation, and tests.
- [ ] Extend candle patterns selectively: morning/evening star, piercing/dark-cloud, tweezer top/bottom, three soldiers/crows, and any other pattern whose geometry can be defined without gap assumptions that fail in 24/7 markets.
- [ ] Keep all same-bar candle observations in one shared price-event group.
- [ ] Forming/ambiguous patterns must not create directional evidence.
- [ ] Do not loosen geometry thresholds to force pattern frequency.

### B3. Multi-timeframe and derivatives context
- [ ] Derive 4h/1d bars from complete 1h canonical bars with exact aggregation and availability timestamps, or use qualified native data where justified.
- [ ] Preserve per-timeframe confirmation and as-of boundaries.
- [ ] Add funding, OI, basis, liquidation, trades, and order-book observations only where source scope and history are valid.
- [ ] Distinguish actual order-book/liquidation evidence from OHLCV-derived PROXY levels.
- [ ] Correlate same-event observations across timeframes and modules to prevent double counting.

### B4. Analytical-core acceptance
- Strict C++ build and full tests pass.
- Prefix stability and immutable fingerprint tests pass.
- Every implemented pattern has positive, negative, forming, invalidation, and edge-case fixtures.
- Live BTC and altcoin samples validate against versioned schemas.
- Evidence groups do not inflate independent evidence counts.
- Analytical output has no authority to create a signal.
- No calibration or predictive-performance claim without OOS evidence.

## Workstream C — C10 and Telegram delivery

- [ ] Connect Analytical Core to C10 through a read-only, versioned contract.
- [ ] C10 must emit exactly nine rows and exactly one of the seven allowed states per asset.
- [ ] Include source/coverage status and a truthful reason on every row.
- [ ] Keep analytical observations separate from strategy verdicts.
- [ ] Keep `actionable=false` unless a strategy independently passes all gates.
- [ ] Verify all required L3 artifacts: signals, history, coverage, provider health, system status, universe manifest, run manifest, release manifest.
- [ ] Confirm Telegram delivery on the protected production branch with duplicate prevention and no credential leakage.
- [ ] Verify no-signal and degraded-data messages; a skipped Telegram job is not a successful delivery test.

## Workstream D — Strategy research without recycling rejected families

### Known rejected families

- LRT / NMT / VTM remain quarantined under the governing source.
- The weekly cross-sectional long-only momentum family using Volume_Z20 + RSI14, BTC moving-average regime, top-two selection, and MA20 / trailing-stop exits is rejected. Its V1/V2/V3 variants must not be rebranded or revived by changing MA periods, breadth thresholds, or stop parameters.
- The historical no-risk-exit reference is not an approved strategy; its excessive drawdown and PBO prevent release.

### New research protocol

- [ ] Build a strategy hypothesis register with explicit novelty checks against the rejected-family graveyard.
- [ ] Each hypothesis must state a numeric hypothesis, a falsification condition, the causal feature set, expected holding period, cost model, and data requirements before backtesting.
- [ ] Use no more than the V21 parameter limit; do not tune on OOS.
- [ ] Compare against EMA Cross, RSI, and Buy & Hold baselines.
- [ ] Use the governing walk-forward design, costs, DSR, PBO, Brier, Win Rate, PF, MaxDD, and Sharpe on OOS only.
- [ ] Run ablation to prove that analytical modules add incremental value rather than merely increasing feature count.
- [ ] If a hypothesis family exhausts v1/v2/v3, invoke the Innovation Protocol; do not create v4.

## Workstream E — Calibration, risk, and paper validation

- [ ] Calibrate probabilities only on data separated from the final OOS test.
- [ ] Report Brier score and calibration curves; otherwise label confidence NOT_CALIBRATED.
- [ ] Compute EV only when win probability, average win/loss, and costs are supported by calibrated OOS evidence.
- [ ] Apply daily/weekly kill switches and correlation/liquidity guards.
- [ ] Keep the system non-actionable until strategy, risk, and release gates all pass.
- [ ] Run 30–60 days of paper/shadow observation before final production decision.

## Workstream F — Release and operations

- [ ] Two consecutive successful production pipeline runs for the applicable L2 gate.
- [ ] Confirm the exact nine-asset C10 report is delivered through Telegram.
- [ ] Confirm provider health, source hashes, run manifests, and historical reports.
- [ ] Confirm no private exchange credentials, trading account access, or order execution exists.
- [ ] Complete final SLRP report and honest release decision: PASS, FAIL, or BLOCKED.
- [ ] Keep every rejected hypothesis and its evidence in the strategy graveyard.

## Branch and merge policy

- Feature work stays on isolated branches and stacked PRs.
- Merge order follows actual dependency: provider/data base → C10 integration → analytical core → read-only C10 analytical integration.
- Re-run required checks after every base/head change.
- Respect repository branch protection and required review. Owner authorization does not permit bypassing GitHub protections.
- Do not merge or activate a feature merely because its isolated unit tests pass.

## Completion definition

The project is complete only when data federation, the frozen nine-asset universe, analytical core, independent validated strategies, risk/release gates, C10 reporting, and Telegram L3 delivery all pass their evidence-backed acceptance criteria. Until then, the correct output is a complete truthful report with no actionable signal, not a fabricated trade.
