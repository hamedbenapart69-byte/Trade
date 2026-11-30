# STAGE 2 — Provider Federation SLRP

Date: 2026-11-30
Controlling source: V21.1 Nine-Asset Data Federation Addendum.
Status: IN PROGRESS — NOT ACCEPTED.

## Objective

Build a field-level provider federation for exactly nine frozen canonical assets. It must retain provider, asset/instrument identity, market scope, field, units, source timestamp, retrieval timestamp, coverage, and REAL / PROXY / UNAVAILABLE classification. Provider-specific JSON must not reach strategy compute directly.

## Acceptance criteria

1. Exactly 9/9 canonical assets are represented in every required market-reference source, with unique and verified mappings.
2. At least two independent market-wide reference sources are live-tested for overlapping fields, including USD price and per-asset source timestamps.
3. No single exchange is required for market-wide reference prices and metadata.
4. Every field used by a signal has field-level source provenance and valid market scope.
5. Every critical field has a qualified source path or is explicitly UNAVAILABLE; no spot/derivatives substitution is allowed.
6. At least one non-exchange market-wide provider is live-tested end-to-end.
7. Provider outage tests prove unrelated adapters continue and missing data fails closed.
8. Fallback equivalence rejects incompatible scope, field, units, interval, instrument identity, history, or timestamp freshness.
9. Actual free-tier quota, attribution, caching, personal/commercial use, redistribution, and geographic-access checks are recorded.
10. No paid or trial-only dependency enters the core path.
11. L1/L2/L3 evidence exists, and two consecutive complete workflow runs preserve the same production source-tree hash.

## v1 — CoinPaprika + DefiLlama candidate

Design: CoinPaprika is the first market-wide aggregator. DefiLlama is a second independent-service price-oracle candidate. Both are normalized against the exact nine-asset canonical manifest; OKX index remains a venue-published composite and is not counted as a second market-wide aggregator.

Implementation:
- CoinPaprika already has live Stage 1 evidence and publishes per-asset last_updated values. Free plan is personal-use only; 20,000 calls/month/IP; up to 10-minute refresh; mandatory Powered by CoinPaprika credit.
- DefiLlama adapter maps the nine canonical assets to fixed provider IDs, checks response symbol, positive finite price, per-asset timestamp, 10-minute age, and confidence >=0.90.
- DefiLlama is disabled in scheduled production until terms, territorial/Iran eligibility, redistribution and underlying source constituent overlap are verified.
- Raw prices, volume, market capitalization, confidence and derived deviations are redacted from the public signals-branch artifact. The in-memory source object remains unchanged for compute and validation.

v1 disposition: IMPLEMENTED AS A CANDIDATE; NOT LIVE-TESTED; NOT ACCEPTED.

## Diagnosis and v2 correction

Observed v1 failure: first C++ PR build completed, but CTest returned 14/15 PASS. The single failure was cfss_unit_tests throwing market_reference_contract_invalid. Evidence from cpp/include/cfss/l1_contract.hpp showed the validator hard-coded providers.size() == 2 and allowed only {coinpaprika, okx_index}. This contradicted the newly added third candidate provider.

Diagnosis: D3 — implementation/contract validator was stale relative to the provider-federation schema. This was a real test failure, not a provider outage.

v2 correction implemented: validator now expects three provider records, requires the DefiLlama section and nine market-wide comparison rows, checks exact canonical uniqueness, validates REAL/PROXY/UNAVAILABLE semantics, timestamps and confidence, and validates the market-wide comparison rows. Standalone and embedded L1 schemas were both moved to market-reference schema 1.1.0.

Second-run evidence: C++ build PASS, CTest 14/15 PASS; cfss_unit_tests still threw market_reference_contract_invalid. Inspection of the exact tested branch revision showed that the provider-set comparison had been expanded, but the original guard providers.size() != 2U remained unchanged. This is a second D3 implementation defect, not a provider-data failure.

v2 correction: the remaining exact-count guard is now changed to 3U in commit 3127d13c1a5b08e234919bd9b101fae8b5498af4. A fresh full C++ build and CTest are still required. No PASS claim until the new run completes.

## v3 reserve

Not built. If v2 fails for a source-level reason after real testing, evaluate a different provider architecture (for example, a provider with a distinct independently documented data lineage and per-asset source timestamps). Do not use CoinMarketCap Keyless as production data: its official guide positions keyless access for evaluation/prototyping. CoinLore response-generation time is not automatically a market-source timestamp and cannot be silently promoted to REAL freshness.

## L1 / L2 / L3 status

- L1 DATA: CoinPaprika live in prior Stage 1 runs; DefiLlama adapter and schema implemented, live call disabled pending review; full two-source independence not proven.
- L2 COMPUTE: canonical adapter boundary and cross-source comparison structure implemented; no strategy consumes the candidate; deviation calibration NOT_CALIBRATED.
- L3 DELIVERY: public market-reference artifact is sanitized and attributed; no new Telegram health delivery for Stage 2 has been independently validated yet.

## Escalation

Do not promote DefiLlama on HTTP 200 alone. Require source timestamp, 9/9 identity mapping, 9/9 fresh observations, confidence, terms, attribution, territorial access, source-methodology/constituent independence, quota and outage tests. If any critical condition is unresolved, retain NOT_VERIFIED / PROXY / UNAVAILABLE and keep the provider out of production routing.

## Budget

Maximum three architectural versions. No parameter relaxation. No live provider opt-in before the required eligibility review. No merge until full C++ build, all CTest cases, both schema checks and policy guards pass.
