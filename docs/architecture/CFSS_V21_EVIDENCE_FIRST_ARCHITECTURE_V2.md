# CFSS V21 — Evidence-First Reference Architecture V2

**Document status:** Engineering refinement for the accepted V21.0 / V21.1 requirements  
**Repository baseline:** \`main\` at \`2fb7b1cb0b1acad6f1590104c040f1304ce5faca\` (observed 2026-11-29)  
**Production language:** C++20 only  
**User delivery:** Private Telegram only  
**Execution boundary:** Public market data; manual trading only  
**Cost boundary:** $0 recurring core dependencies; no paid trial  
**Authority:** This document is additive. It does not change the master source, hard gates, owner-pinned nine-asset list, or approval boundaries.

---

## 1. Architectural decision

Adopt an **evidence-first, provider-federated, event-auditable modular monolith** executed as bounded C++ jobs on GitHub Actions.

Do not introduce always-on microservices, message brokers, databases requiring paid hosting, a browser dashboard, or a second production language. The system's runtime is a scheduled batch process, not a persistent low-latency service. A modular monolith is therefore the smallest architecture that can meet the current operating model without inventing infrastructure that the free-tier budget cannot support.

The system is not organized around exchanges, indicators, or a single score. It is organized around a traceable chain:

**Source capability → immutable observation → canonical record → quality decision → market state → independent hypothesis → statistical qualification → risk decision → signal lifecycle → Telegram receipt.**

Each transition emits an inspectable artifact and a stable identifier. A downstream component may consume only records that passed its declared input contract.

### 1.1 Why this architecture

| Alternative | Decision | Reason |
|---|---|---|
| Single-exchange pipeline | Reject | One venue outage or regional block can degrade the entire data path; venue prices and derivatives fields are not market-wide truth |
| Microservices / always-on streaming stack | Reject for current scope | Adds hosting, networking, operations and cost without a measured requirement; GitHub Actions is a scheduled batch runtime |
| One large C++ executable with provider-specific logic inside strategies | Reject | Couples data vendors to quantitative logic and makes source substitution unsafe |
| Provider-federated modular monolith | Adopt | Preserves C++ production boundary, isolates adapters, enables deterministic batch runs and keeps operating cost at zero |
| Telegram-only delivery | Adopt | Matches the controlling product requirement; no browser dashboard or email dependency |

## 2. Logical architecture

### Plane 0 — Governance and evidence control

Responsibilities:
- Source-of-truth register and document authority.
- Immutable decision register for material architecture/research choices.
- Stage state machine: DESIGNED → IMPLEMENTED → UNIT_TESTED → INTEGRATION_TESTED → LIVE_TESTED → END_TO_END_VERIFIED → ACCEPTED.
- Strategy failure graveyard and anti-recycling checks.
- Build, data, configuration, universe and release hashes.
- Owner-controlled approval references.

Rules:
- Evidence status and product status are separate.
- A green CI badge is not a stage PASS.
- A design or fixture test is not a live-provider test.
- A successful Telegram HTTP response is not proof of a calibrated trading edge.
- Rejected LRT, NMT and VTM remain quarantined. No renamed reconstruction is admitted.

### Plane 1 — Federated acquisition

Adapters are grouped by data domain, not by a universal source priority.

**Class A — Market-wide reference**
- CoinMarketCap, Coinranking and CoinPaprika only when exact free-plan, account, geography and license conditions qualify.
- CoinGecko remains disabled where its published excluded-country terms apply.
- DefiLlama is a separate on-chain/context provider; because its documented methodology says most token prices use CoinGecko, it must not be counted as an independent second spot-price source without asset-by-asset upstream provenance.

**Class B — Venue-native public market data**
- OKX, Binance public endpoints/archives, Bybit, Kraken, Coinbase, KuCoin, MEXC, Bitget and other candidates only after endpoint-specific tests.
- Each record retains venue, instrument, contract type, settlement currency, contract multiplier and market scope.
- Venue adapters never silently relabel their records as market-wide aggregate data.

**Class C — Cross-venue derivatives aggregators**
- Candidate-only until a genuinely free, non-trial endpoint and compatible terms are verified.
- Paid CoinGlass plans are not part of the core path.

**Class D — On-chain / DeFi**
- Chain activity, stablecoin flows, DEX pools, liquidity and protocol context.
- These records cannot substitute for perpetual funding, perpetual OI or executable order-book depth.

**Class E — Historical archives**
- Archive provenance includes publisher, market type, instrument, interval, range, checksum, completeness, retrieval time and license.
- Binance Vision's official dataset terms updated 2026-08-26 limit permitted use to personal non-production research/backtesting. It is therefore RESEARCH_ONLY and is not a production signal input, production fallback, or production strategy-validation source. Results derived from it cannot be promoted into production without independent validation on production-eligible data. See the official [Binance Public Data terms](https://github.com/binance/binance-public-data/blob/master/TERMS_AND_CONDITIONS.md).
- Historical archive success does not prove live endpoint availability or production-use permission.

Each adapter has a bounded request budget, timeout, retry policy, pagination contract, rate-limit handling, schema validation, timestamp validation, circuit breaker, deterministic fixtures and live diagnostics. A missing optional key produces SKIPPED/UNAVAILABLE, never a fabricated response.

### Plane 1.5 — Canonical observation ledger

The raw provider response is parsed into immutable, source-specific observations. The normalized record is not allowed to erase source identity.

Required canonical fields:
- canonical_asset_id and canonical_symbol
- provider_id and provider_asset_id
- provider_instrument_id
- market_scope: SPOT | PERPETUAL | FUTURE | DEX | INDEX | ONCHAIN
- field and value
- unit and quote_currency
- event_timestamp, provider_timestamp and retrieved_at
- interval and history bounds
- coverage ratio, missing intervals and duplicate count
- quality_status and data_class: REAL | PROXY | UNAVAILABLE
- license_status
- raw_payload_hash and adapter_version

Additional invariants:
- Timestamps are UTC epoch milliseconds internally; serialized timestamps include an explicit UTC designator.
- Prices, quantities, contract sizes and funding rates have explicit units.
- Null means unavailable; zero is a real numeric value and must never be used as a missing-value sentinel.
- Every derived feature retains the IDs/hashes of its parent observations.
- A record from one market scope cannot satisfy a dependency declared for another scope.

### Plane 2 — Capability registry and field router

A versioned Provider Capability Registry declares, per provider and field:
- field, market scope and supported canonical assets/instruments;
- units, quote currency, interval and historical depth;
- observed freshness and maximum age;
- observed availability, error rate and rate-limit headroom;
- license and geography status;
- runtime reachability and last verification time;
- REAL / PROXY / UNAVAILABLE eligibility.

A route is eligible only if all required predicates pass:
1. Exact field and market scope match.
2. Canonical identity is unambiguous.
3. Unit, quote currency and interval match.
4. Source timestamp is valid and not in the future.
5. Age is inside the field-specific freshness limit.
6. Coverage meets the pre-registered requirement.
7. License and account eligibility are compatible.
8. The adapter is healthy and has quota headroom.

The route decision is deterministic and recorded. The router does not optimize by silently lowering freshness or coverage thresholds.

**Important distinction:** source selection and cross-source consensus are separate operations. A router can select a valid single source and label it REAL_SINGLE_SOURCE. It cannot claim consensus from one provider.

### Plane 2.1 — Reference consensus and venue market state

Market-wide reference consensus is allowed only for genuinely comparable fields from independent providers:
- same canonical asset;
- same field, quote currency and unit;
- compatible observation-time window;
- independent upstream provenance;
- valid license and fresh timestamps.

When at least two independent observations qualify, preserve both raw values and compute a documented robust reference statistic (median is the default candidate). Outlier rejection thresholds must be pre-registered and tested. The result is labelled AGGREGATED_REFERENCE, never an executable price.

Venue-native perpetual state remains separate:
- venue-specific OHLCV;
- funding and funding interval;
- open interest and units;
- mark/index price and basis;
- trades and order-book depth where truly available;
- contract metadata and status.

No cross-venue series is stitched into a single candle history. If a venue changes, the full series identity changes and the model must know it.

### Plane 2.2 — Market-state reconstruction

Build a point-in-time state vector with orthogonal dimensions rather than one forced market label:
- trend direction and persistence;
- realized volatility level and change;
- range/balance vs directional auction;
- volatility compression/expansion;
- structural transition;
- stress/disorder;
- cross-asset dependence;
- derivatives positioning and funding state;
- liquidity observability;
- data quality and source disagreement.

A state dimension may be UNKNOWN. Unknown is not neutral and must not be replaced by zero.

The short-squeeze safety module is independent from bearish alpha. It returns NORMAL, ELEVATED, HIGH, EXTREME or UNKNOWN. If critical squeeze inputs are missing or contradictory, short approval is blocked.

### Plane 3 — Independent research engines

The engine interface is stable, but implementations remain isolated. Each engine owns:
- hypothesis ID and version;
- mechanism and falsification;
- input capability declaration;
- feature contract;
- regime suitability;
- entry, invalidation and exit logic;
- costs and execution assumptions;
- risk constraints;
- validation plan and metrics;
- lifecycle and failure behavior.

No engine reads provider JSON or calls a network adapter. No engine may inherit a signal or score from another engine.

The architecture provides separate slots for the approved research paths in the controlling source. It does not activate any rejected LRT/NMT/VTM implementation. Research candidates remain hypotheses until registered, implemented and validated.

**Research admission rule:** before coding, compare the candidate mechanism against the failure graveyard. A different indicator set, timeframe, parameterization or ML wrapper is not a new mechanism.

### Plane 3.1 — Hypothesis and experiment registry

Every experiment is registered before its result is inspected:
- unique experiment ID;
- hypothesis and falsification;
- code/config/data hashes;
- symbols and market scopes;
- training, validation, OOS and untouched final-holdout windows;
- primary metric and secondary metrics;
- costs and execution model;
- number of trials and multiple-testing treatment;
- status and decision rationale.

Walk-forward baseline: train 6 months / test 2 months / step 1 month where data history permits. Entry occurs no earlier than the next candle open after confirmation. Costs use the governing commission and slippage assumptions, with one-way/round-trip interpretation explicitly encoded; funding is charged where applicable.

### Plane 3.2 — Statistical qualification

The qualification service computes, per engine and OOS window:
- win rate, PF, expectancy and trade count;
- max drawdown, Sharpe and DSR_Z;
- PBO and multiple-testing controls;
- Brier score and calibration diagnostics when probabilities exist;
- cost contribution, turnover and exposure;
- regime-conditional performance;
- baseline comparisons.

Hard gates remain unchanged: OOS Win Rate >50%, PF >1.40, PBO <0.40, DSR_Z >1.00, with no look-ahead, leakage, survivorship or invalid execution assumptions.

Uncalibrated probability is NOT_CALIBRATED. Non-positive calibrated EV is NO TRADE. A strategy score cannot override failed data or risk gates.

### Plane 3.3 — Independent risk gate

Risk is a separate service, not a strategy feature:
- data-integrity gate;
- regime suitability;
- short-squeeze gate;
- stop/target geometry;
- cost and liquidity checks;
- correlation and aggregate exposure limits;
- daily/weekly kill switches;
- stale-signal and expiry checks.

The risk gate can reject any engine. No alpha score can override it.

### Plane 3.4 — Event-sourced signal lifecycle

A signal is an auditable state machine, not a one-off Telegram text:
- PROPOSED
- QUALIFIED
- PUBLISHED
- ACTIVE (only after its explicit activation condition)
- TARGET_1 / TARGET_2
- STOPPED
- INVALIDATED
- EXPIRED
- DELIVERY_UNKNOWN / DELIVERY_FAILED

Every event includes signal_id, event_id, engine_id/version, asset, timestamps, price source/scope, data hashes, reason code and prior event hash. Event IDs are deterministic and unique. A duplicate event is ignored. Ambiguous Telegram sends are reconciled before retry; they are not blindly resent.

This is a decision-support lifecycle only. It does not read exchange positions or execute orders.

### Plane 4 — C10 reporting and Telegram delivery

Telegram is the sole user-facing channel.

Each completed production scan emits exactly nine canonical asset rows, one of the seven allowed C10 states per asset, plus run-level health:
- BUY_NOW
- SELL_NOW
- CONDITIONAL_BUY
- CONDITIONAL_SELL
- WATCHLIST
- NO_QUALIFIED_SETUP
- MARKET_DATA_DEGRADED

A daily report is guaranteed; a trade is not. No-signal and degraded days still produce all nine rows. Signal details include direction, entry/condition, invalidation, stop, targets, R:R, hypothesis, falsification, calibration state, data class, source provenance and expiry where available.

L3 uses a durable outbox:
1. Reserve deterministic report/event ID.
2. Persist PENDING before network I/O.
3. Send via Telegram.
4. Persist DELIVERED with Telegram message ID only after confirmed success.
5. On uncertain response, persist DELIVERY_UNKNOWN and reconcile before any retry.

No token or API key is emitted in logs, artifacts or messages.

## 3. Production runtime and storage

### 3.1 Runtime

- C++20 production binary.
- GitHub Actions scheduled worker (current baseline cadence: every 4 hours).
- Bounded parallelism per provider and endpoint.
- No persistent process or user-operated device.
- Python remains research/auxiliary only.
- No Cloudflare Pages, web app, email fallback or trading account integration in the production product.

### 3.2 Artifact storage and public-repository boundary

**Verified repository fact:** `hamedbenapart69-byte/Trade` is PUBLIC. The signals branch is therefore public as well. It is not private storage.

The public repository may contain:
- source code, schemas and non-secret configuration;
- run/build/config hashes and source URLs;
- aggregate coverage and provider-health counts;
- non-actionable C10 status rows;
- redacted performance summaries and test evidence.

The public repository must not contain:
- raw provider payloads or full L1 market snapshots;
- API keys, tokens, private Telegram identifiers or secrets;
- actionable signal direction, entry, stop, targets, confidence, hypothesis or falsification details;
- private trade/outcome records or raw market datasets whose terms prohibit redistribution.

The full actionable signal payload is delivered through private Telegram only. Before any branch write, a redaction stage must replace actionable states with `PRIVATE_TELEGRAM_ONLY` and remove all price/level/strategy-detail fields. The original in-memory L2 artifact is consumed by Telegram delivery before public redaction; it is not committed.

The `signals` branch currently contains legacy files. `cpp_runtime/legacy-quarantine-manifest.v1.json` marks superseded LRT/NMT/LFS/NSS and other pre-V21 artifacts as preserved-for-audit and forbidden as V21 production inputs. Existing files were not deleted or rewritten.

GitHub Actions cache is a rolling cache, not durable two-year storage. The current L1 JSON is about 83 MB and is intentionally not committed. Persist only compact, redacted run evidence, source identities, timestamps, checksums and derived coverage metrics. Re-fetch historical data only from sources whose terms permit the intended use. If exact long-term replay of non-redistributable live data becomes mandatory, a separate private storage surface is required and must be approved before provisioning; do not place those bytes in this public repository.

No paid object storage, hidden trial or public raw-data release asset is permitted.

### 3.3 Reproducibility

Every run records:
- source commit and build hash;
- compiler and dependency versions;
- config and universe hashes;
- provider capability-registry version;
- source timestamps and raw payload hashes;
- canonical input hash;
- engine versions;
- report/event hashes;
- Telegram delivery receipt.

Same code + same immutable input + same configuration must produce equivalent canonical output.

## 4. Failure containment

| Failure | Required response |
|---|---|
| One provider timeout / 5xx | Bounded retry, circuit breaker, record failure; unrelated adapters continue |
| HTTP 429 | Honor Retry-After where available; no retry storm; update quota budget |
| Missing API key | SKIPPED / UNAVAILABLE; do not fail unrelated providers |
| Ambiguous asset mapping | Reject mapping; dependent field UNAVAILABLE |
| Stale source | Reject from fresh route; preserve diagnostic |
| Spot/perpetual mismatch | Reject fallback |
| Missing OI/funding/orderbook | Block dependent feature/engine; never synthesize REAL |
| One engine crash | Quarantine engine; still produce nine C10 rows |
| Risk-gate failure | Fail closed; no actionable state |
| Telegram uncertain send | DELIVERY_UNKNOWN; reconcile before retry |
| Storage budget exceeded | Stop data write safely; produce degraded operational report if delivery remains possible |

## 5. Quantitative and operational invariants

1. Exactly nine owner-pinned canonical assets; no substitution or tenth production asset without owner amendment.
2. Exactly nine C10 rows per completed scan.
3. 100% of signal fields have source, scope, timestamp, units and data classification.
4. At least two independent, live-tested, license-eligible market-wide reference providers overlap on the required assets/fields before Stage 2 can PASS.
5. Futures fields retain venue and contract identity.
6. No incompatible fallback or series stitching.
7. 100% of accepted fallback observations pass canonical compatibility checks.
8. Zero exchange trading credentials; zero order-execution paths.
9. Zero paid core dependencies.
10. No actionable signal before the relevant engine, statistical and risk gates pass.
11. Every daily run produces a report or an explicit delivery failure record.
12. No strategy or data gate is relaxed to increase signal count.

## 6. Stage dependencies

- Stage 1: C++ vertical slice and Telegram C10 reporting. Current acceptance record exists for two consecutive main runs; data remained DATA_DEGRADED and strategy engines were disabled.
- Stage 2: provider federation, field-level routing, source fallback, objective universe evidence/freeze and L1/L2/L3 integration. This is the active blocker.
- Stage 3: market regime and independent short-squeeze safety; blocked until Stage 2 PASS.
- Later research/strategy, calibration, risk, backtesting, paper/shadow and final evaluation remain gated by the controlling stage plan.

No downstream strategy can use market-wide spot references as a substitute for perpetual prices, funding, OI or order-book depth.

## 7. Current evidence and limits (2026-11-29)

Verified:
- Stage 1 acceptance artifact on signals branch: \`cpp_runtime/stage1-acceptance-649-attempt-1.json\`; status PASS; accepted main commit \`2fb7b1cb0b1acad6f1590104c040f1304ce5faca\`; two verified main runs #648 and #649; both Telegram deliveries confirmed (message IDs 122 and 123); both data statuses were DATA_DEGRADED; strategy engines empty and signals disabled.
- Market-wide provider discovery probe: only CoinPaprika returned a fresh parsed response; CMC and Coinranking keys were absent; CoinGecko was disabled; zero of nine assets had a two-provider match. Status PROVIDER_DISCOVERY_PARTIAL.
- Binance Vision AVAXUSDT USD-M 1h archive probe: 52/52 monthly archives checksum-verified, 17,520/17,520 hourly bars, 100% coverage, zero missing/duplicate bars. This is one-asset RESEARCH_ONLY evidence, not a production input or fallback because the current official dataset terms limit use to personal non-production research.
- OKX AVAXUSDT perpetual probe: 800 OI rows covering 33.2917 days and 100 funding rows covering 33 days; both marked PASS in the probe. The two-year OKX candle request had 100% row coverage but latest age 1,106 minutes and was marked PARTIAL due staleness. These are AVAX-only observations, not a complete nine-asset federation.

Not proven:
- Two market-wide provider qualification.
- Nine-asset universe freeze.
- Full field-level live fallback for every critical field.
- Stage 2 end-to-end acceptance.
- Any strategy edge, calibration or profitability.
- Exact long-term replay of live OKX OI/funding observations after their public API retention window; the current public repo cannot store raw restricted data.

## 8. Architecture acceptance

This document is an engineering blueprint, not implementation proof. Its design acceptance does not grant production strategy activation or Stage 2 PASS.

The architecture is accepted for implementation only when:
- canonical contracts and registry compile and pass tests;
- two independent market-wide providers are live-tested and license-qualified;
- the exact nine-asset screen is reproducible and owner approval is recorded;
- all critical field routes and fallback rules are tested with real and injected failures;
- C++ L2 consumes canonical records only;
- Telegram L3 delivers a complete nine-row report with idempotency;
- all stage gates and security boundaries remain intact.

**Current design status:** DOCUMENTED / NOT YET IMPLEMENTED AS A COMPLETE V2 PIPELINE.

## 9. Public-output privacy gate

Before the first actionable strategy is enabled:
1. Implement a deterministic public-artifact redactor.
2. Prove with tests that no non-null `entry`, `stop`, `target`, `trigger_price`, `take_profit`, `stop_loss`, `confidence`, `hypothesis`, `falsification` or direction field is committed to the public signals branch.
3. Preserve the full signal payload only in the private Telegram delivery path and ephemeral runner memory.
4. Store only signal IDs/hashes and redacted outcome summaries in public history.
5. Keep all pre-V21 files quarantined; no wildcard loading of legacy artifacts.

A deterministic redactor now exists at `research/redact_public_artifacts.py`, with unit tests and strict public L2/signals/index schemas. The Stage1 workflow on this development branch invokes it after private Telegram delivery and before writing to the public signals branch, then verifies the persisted projection. This is not yet a production claim: it must pass branch CI and a complete Stage1 run after the change is merged.
