# Stage 2 — Provider Federation V2 Evidence (2026-12-01)

**Implementation branch:** `feat/v21-stage2-provider-federation-v2-kucoin-daily-oi-20261201`  
**Verified head at full run:** `2c7d6fc9363d611a9307235c9cbe292dee63211d`  
**Workflow:** [46676682358](https://github.com/hamedbenapart69-byte/Trade/actions/runs/46676682358) — SUCCESS  
**Artifact:** `stage2-provider-federation-v2-46676682358`, artifact ID `15505085001`  
**Artifact ZIP SHA-256:** `072e3c3404905e1d05fdea2c155274a1e0cd58ed7b4b99a5ba3e1bcd0776583f`

## Objective

Resolve the documented KuCoin hourly Open Interest history gap without changing statistical gates, while re-running the full C++ build/test suite and the independent market-reference probes.

## Verified results

### C++ engineering

- Full C++ build of every configured target: **PASS**.
- Full registered CTest suite: **16/16 PASS**, 0 failed.
- Provider federation reference probe: live run, nine canonical assets.
- KuCoin daily OI live probe: 9/9 assets passed.

### Market-wide reference providers

- CoinPaprika: live reference records for 9/9 assets.
- Coin Metrics Community ReferenceRateUSD: live reference records for 9/9 assets.
- CMC keyless optional probe: schema invalid; not used as a dependency.
- Nine cross-source comparisons were emitted.
- Observed CoinPaprika-vs-CoinMetrics price deviation: **0.3155%–0.4952%**.
- Timestamp skew: **235,000 ms** in the captured run; CoinPaprika record age approximately 240.9 seconds and Coin Metrics record age approximately 5.9 seconds.
- The two providers' underlying market constituents have not been independently audited. Organization-level distinction is not sufficient proof of independent data methodology.
- Both providers remain `production_eligible=false`; no source is promoted by HTTP success or numerical concordance alone.

### KuCoin daily Open Interest

Official UTA daily endpoint tested from GitHub Actions:
`GET https://api.kucoin.com/api/ua/v1/market/open-interest?symbol=...&interval=1day&startAt=...&endAt=...&pageSize=100`

For each of BTC, ETH, SOL, BNB, XRP, DOGE, ADA, LINK and AVAX:
- 31 unique daily observations.
- 30-day observed timestamp span.
- 0 duplicate timestamps.
- 0 gaps greater than 36 hours.
- No account or authentication required for the tested public endpoint.
- The response did not expose USD notional. The adapter therefore keeps `open_interest_value_usd=UNAVAILABLE` until a separately tested, timestamp-aligned valuation method exists.
- This is a live technical coverage result, not proof of licensing, contractual, geographic, or production eligibility.

The provider registry has been updated to record the daily OI evidence while preserving `production_eligible=false`.

## Why Stage 2 is still BLOCKED

The workflow is an engineering/probe PASS, not a Stage 2 acceptance PASS.

1. CoinPaprika/Coin Metrics underlying constituent independence is `NOT_VERIFIED`.
2. CoinPaprika personal-use and attribution scope remains subject to owner review; Coin Metrics Community non-commercial licence/geography remains unconfirmed for this use.
3. KuCoin licence and geographic eligibility are not provider-confirmed.
4. KuCoin daily OI USD notional is unavailable; no unverified price-derived value is silently inserted.
5. The production `market_pipeline` still invokes the existing venue collector rather than consuming a provider-registry-driven field router. The new `provider_federation.hpp` route helper is unit-tested but not yet integrated into the production L1 orchestration.
6. Venue fallback equivalence, outage isolation, and all-nine C10 behavior under provider outages are not yet demonstrated.
7. This workflow does not perform the complete Stage 2 Telegram/reporting L3 path.

## Disposition

- **L1 DATA:** PARTIAL — live reference and daily OI coverage evidence exists; legal/provider eligibility and complete field-level production routing remain unresolved.
- **L2 COMPUTE:** ENGINEERING PASS — full build and 16/16 CTest pass; field router helper is not yet production-orchestrated.
- **L3 DELIVERY:** NOT_TESTED in this Stage 2 V2 workflow.
- **Stage 2 overall:** **BLOCKED / NOT_ACCEPTED**.
- `signals_enabled=false`; `order_execution_enabled=false`.

## Version diagnosis

- **V1 finding (D1 — Data):** KuCoin's hourly OI adapter had only approximately 7 days of observed history, below the 30-day requirement.
- **V2 design change:** use the official UTA `1day` historical OI endpoint, rather than assuming the hourly endpoint is the only history path.
- **V2 result:** daily OI 30-day coverage passed 9/9; USD notional, terms, geography, and production routing remain open.
- No V3 is justified at this point because V2 resolved the specific historical-depth defect. Remaining blockers are separate qualification/integration requirements, not a reason to tune the V2 probe.

## Reproduction

1. Checkout commit `2c7d6fc9363d611a9307235c9cbe292dee63211d`.
2. Run `cmake -S cpp -B build -DCMAKE_BUILD_TYPE=Release`.
3. Run `cmake --build build --parallel 2`.
4. Run `ctest --test-dir build --output-on-failure --verbose`.
5. Run the workflow [46676682358](https://github.com/hamedbenapart69-byte/Trade/actions/runs/46676682358) to reproduce the live public endpoint probes.

Raw market data is not included in the repository or artifact. Only sanitized coverage and metadata are retained.
