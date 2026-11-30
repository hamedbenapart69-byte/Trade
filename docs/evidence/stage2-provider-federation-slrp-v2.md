# STAGE 2 — PROVIDER FEDERATION & NINE-ASSET EVIDENCE

**Controlling specification:** V21.1 Data Federation Addendum  
**Implementation branch:** \`v21.1/stage2-architecture-and-federation-v2\`  
**Baseline main commit:** \`2fb7b1cb0b1acad6f1590104c040f1304ce5faca\`  
**Status:** v1 FAIL / v2 DESIGN COMPLETE / v2 IMPLEMENTATION NOT YET ACCEPTED  
**Production remains fail-closed:** no strategy engine is enabled; no trade execution exists.

## Objective

Replace the single-source market-wide reference path with a field-level, provider-neutral federation; prove exact nine-asset identity and data quality; preserve venue-specific derivatives provenance; and complete L1, L2 and Telegram L3 without paid dependencies or exchange-account access.

## Acceptance criteria (binding)

1. Exactly nine owner-pinned canonical assets, with BTC included and no substitutions.
2. At least two independent, fresh, license-eligible market-wide providers overlap on all nine required assets for the reference fields.
3. No single exchange is mandatory for market-wide references.
4. 100% of fields used by an engine have provider, scope, timestamp, units, data class and provenance.
5. Every critical field has a qualified source path or is explicitly UNAVAILABLE.
6. At least one non-exchange market-wide provider is live-tested end-to-end.
7. Provider outage tests prove unrelated adapters continue.
8. Invalid fallback is rejected for asset, scope, field, unit, interval, time range or methodology mismatch.
9. Actual free-tier quota, account eligibility, license and attribution are recorded.
10. No paid/trial dependency; no exchange trading keys or order path.
11. C++ L2 consumes canonical records; strategies cannot call provider APIs.
12. Exactly nine C10 rows; Telegram delivery and deduplication are verified.
13. Universe freeze is reproducible and owner approval is referenced.
14. Existing statistical/risk gates remain unchanged.

## v1 — Provider discovery probe

**Assumption:** the currently available public market-wide provider candidates can provide at least two license-eligible, fresh sources for all nine assets without requiring an owner-supplied API credential.

**Evidence:** GitHub Actions run \`46288141254\`, artifact \`v21-provider-federation-live-evidence\`, file \`provider-federation-discovery.v1.json\`, generated \`2026-11-29T17:11:36Z\`.

Observed:
- CoinPaprika: HTTP 200, 2,000 parsed tickers, FRESH, license marked PERSONAL_USE_ONLY.
- CoinMarketCap: NOT_CONFIGURED; \`CMC_PRO_API_KEY\` absent; keyless evaluation path not counted for production.
- Coinranking: NOT_CONFIGURED; \`COINRANKING_API_KEY\` absent.
- CoinGecko: DISABLED_BY_PROVIDER_TERMS; no request issued.
- Fresh license-eligible provider count: 1.
- Two-provider matched assets: 0/9.
- Discovery status: PROVIDER_DISCOVERY_PARTIAL.
- Production universe: DISCOVERY_ONLY_NOT_FROZEN.

**v1 result: FAIL.**

### Diagnosis

- **D1 — DATA:** only one provider yielded fresh parsed observations; no second provider overlapped across the nine candidates.
- **D6 — EXPECTATIONS:** the v1 assumption that the second source would be usable keylessly was false. The current Coinranking free plan requires an API key; CMC production qualification requires its authenticated free Basic key and account eligibility. HTTP reachability alone cannot qualify a provider.
- **D2 — ASSUMPTION (license boundary):** a free keyless plan is not equivalent to permission for public redistribution. CoinPaprika Free is personal-use only; keep the output private to the owner, do not publish raw ticker payloads, and include the required attribution. If the delivery audience or use changes, re-qualify the license before use.
- **D3 — IMPLEMENTATION:** the first federation candidate seed used provider-specific external IDs (`bitcoin`, `ethereum`, etc.) as canonical IDs. The production universe uses `cfss:asset:<SYMBOL>`; the mismatch is now corrected in v2, and the L1 contract checks exact canonical ID and symbol equality. The candidate screen's instrument availability is also a per-field object, not a string; the corrected screen tests validate instrument identity independently from field availability.
- **D2 — TERMS / PRODUCTION ELIGIBILITY:** Binance Vision's official dataset terms updated 2026-08-26 restrict use to personal non-production research/backtesting. The AVAX archive probe is valid archive-integrity evidence only; it is RESEARCH_ONLY and cannot count as a production source, production fallback or production strategy-validation dataset.

No acceptance threshold was relaxed. No production universe was frozen.

## v2 — Operational multi-provider field federation

**Changed assumption:** a discovery-only probe is insufficient. The system needs a quota-aware, authenticated optional-provider path integrated into the production L1 contract, with per-field capability declarations, canonical provenance, explicit license states, and deterministic failure isolation. A provider is counted only after the exact key, account, terms, runtime and nine-asset overlap are verified.

**Design changes:**
1. Preserve CoinPaprika as a personal-use reference candidate only while the product remains private to the owner, raw market data is not redistributed, and required attribution is present.
2. Add Coinranking Free as a second market-wide candidate through \`COINRANKING_API_KEY\`; the free plan is listed at $0, 5,000 calls/month, one key and no credit card. Account issuance and jurisdiction eligibility remain unverified until a real key is issued and accepted.
3. Keep CoinMarketCap as an optional third candidate. Do not count it until authenticated free Basic access and account eligibility are confirmed. Do not use CMC keyless diagnostic responses as production evidence.
4. Keep CoinGecko disabled under the current excluded-country terms.
5. Do not count DefiLlama as an independent spot-price source by default: its own methodology states that almost all tokens are priced using CoinGecko. It remains an on-chain/context provider.
6. Replace the fixed ten-call Coinranking pattern with a quota-aware request budget. Current candidate implementation uses one listing plus nine detail calls per scan (10 calls). At six scans/day this is 1,800 calls/month before retries. The retry policy must cap the worst-case monthly budget below 5,000; the current three-attempt behavior could reach 5,400 calls/month and therefore requires correction or cache reuse before production.
7. Cache identity mappings and static metadata; refresh price observations at the registered cadence. Do not cache stale quotes as fresh.
8. Integrate the market-wide federation result into the C++ L1 artifact and L2 gate. The L2 gate must distinguish reference consensus from venue-specific perpetual fields.
9. Use deterministic capability routing and strict fallback compatibility; no spot/perpetual substitution.
10. Preserve provider health, quota budget, attribution, license status, and raw payload hashes in internal evidence.

**v2 status:** PARTIAL IMPLEMENTATION / OFFLINE C++ TESTS PASS / LIVE PROVIDER GATE NOT PASSED.
- C++ provider federation probe, field capability registry and per-asset price routes added.
- L1 contract now embeds and validates the federation artifact; L2 admission reads the nested federation status and requires the exact nine-asset frozen state.
- Canonical IDs are aligned to `cfss:asset:<SYMBOL>`.
- Coinranking retry count is capped at two attempts per request; the 31-day worst-case request budget is 3,720.
- The nine-asset screen was ported to consume the nested L1 market-reference federation artifact.
- The live provider gate still requires an actual second eligible provider and a verified universe freeze; neither has been proven.

**v2 acceptance:** not granted. It requires real provider key issuance and live tests, complete nine-asset matches, full L1/L2/L3 integration and the 14 criteria above.

## Supporting venue/archive evidence (not a substitute for market-wide federation)

A separate read-only Binance Vision probe (run \`46289444080\`, artifact \`binance-vision-usdm-futures-probe\`) verified:
- AVAXUSDT USD-M linear perpetual 1h archive: 52/52 monthly archives checksum-verified; 17,520/17,520 unique bars; 100% coverage; zero missing bars, duplicates or extra timestamps; maximum gap one hour.
- OKX AVAX-USDT-SWAP: 800 OI rows covering 33.2917 days; 100 funding rows covering 33 days.
- OKX AVAX 1h OHLCV: 17,520/17,520 bars, but latest source age was 1,106.09 minutes and status PARTIAL due staleness.

This proves a one-asset archive-integrity result only. Because the current Binance Vision dataset terms restrict use to personal non-production research, it is not eligible for production signals or production fallback. It does not prove all nine assets, live Binance access, two market-wide providers, or a complete production fallback route.

## L1 / L2 / L3 requirements

**L1 DATA**
- Independent aggregator snapshots and venue-native futures observations remain separate domains.
- Nine canonical identity matches; field-level source and license provenance.
- Historical archive checksums and completeness.
- Provider outage, rate-limit, stale, malformed and pagination evidence.

**L2 COMPUTE**
- Canonical records only.
- Capability registry and deterministic route decision.
- Fallback equivalence and fail-closed tests.
- Nine C10 states exactly once each.
- No engine enabled by Stage 2 alone.

**L3 DELIVERY**
- Nine-row private Telegram status report.
- Provider and coverage health.
- Clear DATA_DEGRADED / UNAVAILABLE labels.
- Confirmed Telegram receipt and durable outbox deduplication.

## SLRP report

\`\`\`text
STAGE 2 — PROVIDER FEDERATION & NINE-ASSET EVIDENCE
├── Acceptance: 14 criteria; two independent live market-wide providers; exact nine-asset evidence; L1/L2/L3
├── v1 → FAIL → D1/D6 + one fresh provider, 0/9 two-source matches, two optional keys absent
├── v2 → PARTIAL IMPLEMENTATION / TESTS PASS / LIVE FAIL → D1/D2: no second credentialed provider; no frozen universe; Binance Vision research-only
├── v3 → NOT_BUILT → R11; v2 implementation has not yet completed live acceptance
├── Active: v2 implementation; production remains fail-closed
└── Handoff: remain in Stage 2; no Stage 3 until Stage 2 PASS and required approval
\`\`\`

## Five-question self-critique

1. Future data used? No claim of strategy performance; provider discovery is a point-in-time live probe.
2. Params tuned on test? No strategy parameters were tuned.
3. Costs included? No trade simulation is performed in Stage 2.
4. No-signal report? Existing Stage 1 reports degraded/no-qualified status; Stage 2 must preserve nine rows under every failure mode.
5. Weakest assumption? The second provider account/key can be issued and used lawfully from the actual GitHub Actions runtime; this remains unverified.

**Budget:** v1 consumed; v2 is the only active redesign; v3 remains unavailable unless v2 produces a measured FAIL. No acceptance criteria were changed.


## Latest v2 live revalidation — 2026-11-30

Workflow run: 46405899060; artifact: 15370459992.

- C++ provider probe build: PASS.
- Provider policy schema: PASS.
- Discovery artifact schema: PASS.
- CoinPaprika: HTTP 200, 2,000 tickers, FRESH; one source only.
- Fresh production-eligible provider count under the current private-use policy: 1.
- Matched two-source assets: 0/9.
- Real multi-source price routes: 0/9.
- CoinMarketCap/Coinranking remain disabled and were not queried. No personal account eligibility was declared.
- CoinGecko remains disabled by provider terms.
- Other candidates remain disabled pending valid licence, account, jurisdiction, freshness and exact nine-asset evidence.

**v2 result remains FAIL.** This run proves the C++ implementation and both JSON contracts work, but the required second independent provider is absent. Stage 2 remains fail-closed; no L1/L2/L3 production promotion and no production strategy engine is enabled. Research-only work continues independently.
