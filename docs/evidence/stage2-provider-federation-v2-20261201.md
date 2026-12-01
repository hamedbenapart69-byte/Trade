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


## Follow-up engineering update — 2026-12-01

**Latest implementation head:** `5f8a980752ceffa973f30052ebf22807995d7b4a`  
**Scope:** data-unit integrity, KuCoin adapter regression tests, and expanded live endpoint coverage.

### Changes committed

1. KuCoin's `turnoverOf24h` is now represented as `turnover_24h_quote`, with its quote currency retained. It is no longer mislabeled as USD.
2. OKX and KuCoin venue turnover is kept as quote-denominated notional (USDT). `turnover_24h_usd` remains unavailable until a timestamp-aligned, independently qualified USDT/USD conversion is supplied. The USD liquidity gate cannot accept raw USDT values.
3. OHLCV parsing now rejects invalid candle geometry (including high/low/open/close inconsistencies), non-positive timestamps, incomplete candles, and invalid volumes.
4. Added `kucoin_provider_tests` for contract normalization, XBT-to-BTC mapping, quote-unit preservation, OHLCV validation, funding parsing, OI parsing, and pagination.
5. Added a nine-asset live bundle probe for 7-day 1h OHLCV, 30-day funding history, and 7-day 1h OI. It stores only sanitized coverage metadata; raw market rows are not persisted.
6. The Stage 2 workflow now fails if the daily OI or bundle probe exits unsuccessfully, if any target asset is missing, or if a field-level error is present. It no longer treats a successful process exit alone as evidence of probe acceptance.
7. The Stage 2 workflow cancels superseded runs so an older commit cannot be mistaken for the latest branch result.

### Verification state at this commit

- Root repository CI on parent commit `ed8cf86dd64af475b79de08970bda26587c3ef23`: **SUCCESS** (run [46702498634](https://github.com/hamedbenapart69-byte/Trade/actions/runs/46702498634)).
- C++ Stage 2 workflow on that parent commit: **IN_PROGRESS at the time of this update** (run [46702498743](https://github.com/hamedbenapart69-byte/Trade/actions/runs/46702498743)).
- An earlier C++ run on pre-fix commit `93f030bd06bd77b85f5e1315370d935af15f6971` failed compilation because `okx_provider.hpp` still referenced the removed `turnover_24h_usd` member. Those four stale member references were corrected in the subsequent implementation commits. The failed run is retained as regression history and is not counted as a final result.
- The latest head `5f8a980752ceffa973f30052ebf22807995d7b4a` requires its own C++ workflow result; no PASS is claimed here.

### Corrected integration boundary

The provider field router is integrated for the market-reference price fields through `fetch_market_reference`. It is **not yet integrated for the production OHLCV, funding, and open-interest collection path**. The KuCoin bundle probe is a live technical test, not production routing.

### Eligibility remains unchanged

- KuCoin: `production_eligible=false`; public endpoint behavior can be tested, but licence and geographic eligibility are not provider-confirmed.
- CoinPaprika and Coin Metrics: `production_eligible=false`; underlying constituent independence and permitted use remain unresolved.
- OKX: not promoted for this project because the current provider register records its Iran terms restriction.
- No provider was promoted by this code change.
- `signals_enabled=false`; `order_execution_enabled=false`.

**Stage 2 remains BLOCKED / NOT_ACCEPTED until the latest C++ run passes, the production field router is integrated and tested, and provider eligibility/independence requirements are resolved.**


## Live bundle verification — 2026-12-01

**Workflow:** [C++ Stage 2 provider federation V2](https://github.com/hamedbenapart69-byte/Trade/actions/runs/46705230483)  
**Commit:** `8a49858805ee320cb41266761d6ea16ea2465af9`  
**Artifact:** `stage2-provider-federation-v2-46705230483.zip` (artifact ID `15519165540`)

### Automated verification

- C++20 build: **PASS**
- C++ regression/contract suite: **17/17 PASS**
- Fail-closed L1/L2 run with no qualified production provider: **PASS**
- Market-reference provider probe: **PASS as diagnostic only; no provider promoted**
- KuCoin daily OI probe: **PASS, 9/9 symbols**
- KuCoin required bundle fields: **PASS, 9/9 symbols**
- Bundle field errors: **0**

### Live data coverage observed

| Field | Per-symbol observations | Observed coverage | Result |
|---|---:|---:|---|
| 1h OHLCV | 168 | 6.9583 days | PASS |
| Funding | 90 | 29.6667 days | PASS |
| 1d Open Interest — standalone probe | 31 | 30 days | PASS |
| 1d Open Interest — normalized bundle | 30 | 29 days | PASS |
| 1h Open Interest | 145 | 6.0 days | PARTIAL |

The 7-day hourly OI acceptance check remains **FAIL / INSUFFICIENT_COVERAGE**. The observed 6-day hourly series is separately classified as PARTIAL; it is not promoted to a 7-day history. The 30-day daily OI series is the required historical OI input for this technical probe.

### Production disposition

The workflow's SUCCESS means that the code, tests, fail-closed behavior, and required live technical probes passed. It does **not** mean that KuCoin is production-qualified.

- `production_eligible=false`
- `license_status=NOT_VERIFIED`
- `geography_status=GITHUB_ACTIONS_LIVE_ONLY_NOT_PROVIDER_CONFIRMED`
- USD notional for OI and quote turnover remains `UNAVAILABLE` pending aligned, qualified price conversion
- No provider was promoted
- No actionable signals were enabled
- No trade execution capability was added

The production L1/L2 output therefore remains `MARKET_DATA_DEGRADED` for all nine symbols. The current field router is still integrated for market-reference prices only; production OHLCV, funding, and OI field-level routing remains unfinished.

**Stage 2 disposition: TECHNICAL PROBE PASS / PRODUCTION FEDERATION NOT ACCEPTED.** Provider eligibility and production field routing remain blocking requirements.
