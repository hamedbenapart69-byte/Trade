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

## CoinMarketCap alternative evaluation (not yet integrated)

A read-only CoinMarketCap connector snapshot resolved and returned all nine canonical assets with per-asset last_updated_time values. The observed quote timestamps ranged from 2026-11-30T14:58:18.019Z to 2026-11-30T14:58:18.210Z. Canonical numeric ID mapping returned:

| Asset | CMC ID |
|---|---:|
| BTC | 1 |
| ETH | 1027 |
| SOL | 5426 |
| BNB | 1839 |
| XRP | 52 |
| DOGE | 74 |
| ADA | 2010 |
| LINK | 1975 |
| AVAX | 5805 |

This connector snapshot is a mapping/field-availability observation only. It is not a GitHub Actions API integration test and does not count toward Stage 2 acceptance.

CoinMarketCap's official pricing page currently lists Basic as FREE, with 15,000 monthly API credits, 50 requests/minute, 60-second update frequency, one API key, and a Commercial use license. The keyless public subset is explicitly positioned for prototyping/evaluation; production use should use the authenticated Basic endpoint and API-key header. A production CMC adapter is therefore a strong possible v2 alternative if a legitimate free Basic key is available and the exact terms/territorial access are verified. No CMC key is present in this branch, no CMC secret was read, and no key/account has been created.

Official sources:
- https://coinmarketcap.com/api/pricing/
- https://coinmarketcap.com/api/documentation/pro-api-reference/keyless-public-api/
- https://coinmarketcap.com/api/resources/coinmarketcap-keyless-public-api-guide-developers-guide/

CMC v2 has not been implemented because the current v2 correction for the actual D3 validator failure is still awaiting a fresh full test. No v3 is built.

## Public-branch retention correction

The public signals branch was inspected through its Git tree. The prior run manifests claimed market_reference was retained, but the actual allowlisted persistence step did not copy artifacts/market_reference.v1.json and no corresponding market-reference file existed under cpp_runtime. Therefore the historical retained_in_signals_branch=true flag was inaccurate; it does not prove that raw market data was published. Historical manifests were not rewritten.

The Stage 2 branch now:
- emits a sanitized public summary only;
- copies it as cpp_runtime/market-reference-{run_id}.json;
- sets the manifest path to that exact branch location;
- verifies the remote file with cmp against the sanitized local artifact;
- requires the current run's market-reference file to exist in the signals branch.

This is a D3 implementation/data-retention correction. It must pass the fresh workflow before being considered complete.

The persistence metadata gate is also corrected: retained_in_signals_branch is true only when GITHUB_EVENT_NAME is not pull_request and GITHUB_REF is exactly refs/heads/main. The workflow copies the sanitized file from artifacts/market_reference.v1.json to cpp_runtime/market-reference-{run_id}.json, checks the declared manifest path, verifies the remote file exists, and byte-compares it to the sanitized local artifact. The workflow also validates the public artifact against market-reference.v1.schema.json and checks its SHA-256 and byte count.

## Third validation finding — nested JSON Schema resource identity

PR workflow run 803 produced:
- C++20 production build: PASS.
- C++ unit/contract tests: PASS.
- Real L1/L2 collection: PASS, exact 9/9 assets; final log marker V21_1_NINE_ASSET_L1_L2_PASS assets=9. Each completed asset row logged 17,532 candles, 90 funding observations, 720 OI observations, and zero collection errors.
- L1 JSON Schema validation: FAIL. AJV could not resolve #/$defs/coinpaprikaAsset because the embedded marketReference schema had been replaced without preserving its own $schema/$id resource identity.

Diagnosis: D3 — schema resource packaging/URI resolution, not market data or C++ computation.

Correction: standalone market-reference schema now declares draft 2020-12 and its own stable $id; the identical self-contained schema is embedded into the L1 schema. Fresh AJV validation is pending. The public market-reference artifact validation was skipped after the L1 schema step failed, so no schema PASS is claimed yet.

## Fourth validation finding — AJV URI format plugin

The post-schema-resource correction run (workflow run 46446467248, job 141946226389) reached the live L1/L2 stage successfully:
- C++20 configure/build and CTest: PASS.
- OKX L1 collection: 9/9 canonical assets; 17,532 hourly candles, 90 funding observations and 720 OI observations per asset; zero collection errors.
- C10/L2 exact-nine check: PASS.
- L1 JSON Schema validation: FAIL before validating the instance because AJV 8 does not bundle JSON Schema string formats by default. The exact error was: `unknown format "uri" ignored in schema at path "#/properties/attribution/items/properties/source_url"`.

Diagnosis: D3 — CI validator dependency configuration, not a malformed URI value, provider failure or C++ data defect.

Correction: pin `ajv-cli@5.0.0` and `ajv-formats@3.0.1`, load the plugin using AJV CLI `-c ajv-formats`, and apply the same validator configuration to L1, market-reference, universe, release, run-manifest and L2 schemas. The Stage 2 contract workflow also compiles both the standalone market-reference schema and the embedded L1 schema using this pinned format-aware validator.

The correction is committed in:
- `80a7e1dc31117b57038acedcc62132e0258d35c2` — production workflow validator setup.
- `bb56cb3a79a231bfac21a9c8a515a00c29471bfe` — Stage 2 standalone/embedded schema compilation.

Fresh workflow validation is pending. No schema PASS or Stage 2 acceptance is claimed until the new jobs complete.


## Fifth validation result — pinned format-aware AJV contract workflow

GitHub Actions workflow run **46459091544** (C++ Stage 2 Provider Federation Contract, run number 48), job **141990313223**, completed successfully on the Stage 2 branch head at the time of execution.

Evidence from the job log:
- All C++ targets built successfully.
- CTest: **15/15 PASS**, 100% tests passed, zero failures.
- Pinned AJV dependencies installed: `ajv-cli@5.0.0` and `ajv-formats@3.0.1`.
- Standalone `contracts/market-reference.v1.schema.json`: AJV compile PASS.
- Embedded `contracts/l1-market-data.v1.schema.json`: AJV compile PASS.
- Standalone/embedded v1.1.0 structural contract checks: PASS.

This resolves the previously observed D3 validation defects: stale provider-count guards, nested JSON Schema resource identity, and the missing URI format plugin. The current Stage 2 contract workflow is therefore CI-PASS. It does **not** establish live DefiLlama eligibility, two-source independence, field-level provider routing, or full Stage 2 L1/L2/L3 acceptance. The separate Stage 1 live workflow on the PR branch remains in progress and is required for fresh live-data and artifact-retention evidence.


## Sixth validation result — PR live L1/L2 vertical slice

GitHub Actions run **46459092232**, job **141991918440**, completed successfully for the PR branch.

Verified from the job steps and log:
- C++20 configure/build: PASS.
- Full registered CTest suite: PASS.
- Live OKX L1 collection: PASS; log marker `CPP_L1_COLLECTED provider=okx symbols=9`.
- L2 artifact creation: 9 instruments.
- Exact-nine gate: `V21_1_NINE_ASSET_L1_L2_PASS assets=9`.
- Required artifacts created: universe manifest, release manifest, market-reference summary, signals, history, performance, coverage, system status and run manifest.
- AJV validation passed for L1, market-reference, universe, release, run-manifest, L2, signals, performance, coverage and system-status schemas.
- Market-reference artifact validation passed; its SHA-256 and byte count matched the run manifest (`MARKET_REFERENCE_PUBLIC_ARTIFACT_HASH_AND_SIZE_PASS`).
- History CSV header/row-count and artifact-integrity checks passed.

**Scope limitation:** this was a `pull_request` event. Telegram outbound/inbound, signals-branch persistence, and the main-branch two-run acceptance gate were correctly skipped by workflow conditions. Therefore this is fresh PR L1/L2 evidence only, not a production L1/L2/L3 acceptance run. The main-branch Stage 1 operational acceptance remains the independently verified #654/#677 evidence in the Stage 1 ledger.
