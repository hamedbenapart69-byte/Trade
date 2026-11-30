# Stage 2 — Provider candidate evidence (2026-11-30)

## Decision record

DefiLlama's free public price endpoint is a technically suitable **candidate** for a second non-exchange price reference. It is not promoted to a production-qualified source in this change.

The C++ adapter:
- maps the exact nine canonical assets to fixed DefiLlama coingecko: identifiers;
- validates the provider-returned symbol, positive finite price, per-asset timestamp, and confidence;
- applies a 10-minute maximum age and a 0.90 confidence floor;
- emits PROXY for stale or low-confidence price values and UNAVAILABLE for missing or mismatched mappings;
- records the source timestamp and age per asset;
- compares CoinPaprika and DefiLlama prices separately from the OKX index comparison;
- keeps the live call disabled unless CFSS_ENABLE_DEFILLAMA_EVALUATION=1 is explicitly present.

## Official-source evidence

1. DefiLlama API documentation states that its free public API needs no key and lists the coins/prices/current/{coins} endpoint. Its token-pricing documentation says the response contains a per-token timestamp and confidence, and identifies confidence >= 0.9 as the expected strong-confidence level:
   - https://api-docs.defillama.com/
   - https://docs.llama.fi/list-your-project/how-to-request-token-pricing

2. DefiLlama Terms of Use (effective 2025-06-24) state:
   - the service is controlled from the UAE and does not represent that content is lawful in other jurisdictions; users are responsible for local compliance;
   - the general licence is for personal, non-commercial use;
   - Clause 8 restricts republishing data without permission and restricts programmatic API access to the official public API.
   - https://defillama.com/terms

3. CoinPaprika's official API page states that its free tier is personal-use only, provides 20,000 calls/month per IP, and publishes price updates within 10 minutes. Its API terms require attribution and prohibit bulk redistribution without written permission:
   - https://coinpaprika.com/api
   - https://coinpaprika.com/terms-api

4. CoinMarketCap's Keyless Public API has no account/key requirement for supported endpoints, but its own developer guidance describes this route as evaluation/prototyping and directs production usage to an authenticated API plan. It is therefore not treated as a production-free source in this change:
   - https://coinmarketcap.com/api/documentation/pro-api-reference/keyless-public-api
   - https://coinmarketcap.com/api/resources/coinmarketcap-keyless-public-api-guide-developers-guide/

## Eligibility and limitations

- DefiLlama terms eligibility: NOT_VERIFIED.
- DefiLlama territorial / Iran eligibility: NOT_VERIFIED; the terms place local compliance responsibility on the user and do not affirm Iran eligibility.
- DefiLlama redistribution: RESTRICTED; the adapter is disabled by default to avoid putting its data into scheduled production artifacts before review.
- DefiLlama constituent independence from CoinPaprika: NOT_VERIFIED; both are separate services, but the underlying market-source overlap has not been proven.
- CoinPaprika personal-use suitability: source terms identify a personal-use free tier, but project-specific legal eligibility and territorial access are not independently certified here.
- No source is promoted based solely on HTTP 200, endpoint reachability, or a successful parser test.

## Stage 2 status

IMPLEMENTED: candidate adapter, canonical mapping, per-asset freshness/confidence checks, schema extension, regression tests.

UNIT_TESTED: pending GitHub CI result.

LIVE_TESTED: not performed by this change; live calls remain opt-in and disabled by default.

END_TO_END_VERIFIED: not achieved.

ACCEPTED: not achieved.

The production provider-federation gate remains INCOMPLETE. No strategy signal is enabled by this candidate.

## Public repository retention audit

The repository visibility is confirmed as public. The two latest qualifying main-run manifests (run IDs `okx-cpp-1795969497362` and `okx-cpp-1795991157066`) marked the market-reference artifact as retained in the `signals` branch and recorded these hashes:

- `bb0df7bf6a45198172abab103f97ebdc6987549c98b2e14ba63fc5176d1f2b4b`
- `5928969430902c8e31b67f7ae1094f6dc2425edafcf6402484162d66d2a5af2c`

A direct GitHub tree inspection of the public `signals` branch and its `cpp_runtime` directory found no market-reference artifact at the manifest path or under the expected runtime directory. The workflow copies a fixed allowlist of artifacts into `signals-state/cpp_runtime`; market_reference was absent from that allowlist. Therefore the old `retained_in_signals_branch=true` metadata was inaccurate. The hashes prove the local artifact content existed at run time, but do not prove that the raw file was published. No public raw-data exposure is claimed from this evidence.

The Stage 2 branch corrects this mismatch:
- the market-reference summary is sanitized before publication;
- only price-free provenance, freshness, confidence-status, mapping and provider-health metadata is copied to `cpp_runtime/market-reference-{run_id}.json`;
- the run manifest points to that exact branch path;
- the workflow verifies the persisted file against the sanitized local artifact;
- mandatory CoinPaprika attribution is included.

Historical run manifests have not been rewritten. Their old retention flags remain an audit discrepancy, and no destructive Git history rewrite has been performed.
## CoinPaprika licence clarification

The provider's current official API page and API terms (terms page last updated February 2026) distinguish:
- Free/keyless: 20,000 calls/month per IP, personal use only, with data refresh up to 10 minutes.
- Attribution: a "Powered by CoinPaprika" credit is required.
- Redistribution: bulk redistribution and customer-facing display/sharing require explicit permission / Enterprise licensing.

The private compute path uses CoinPaprika for personal market-reference validation only. The public signals-branch artifact now strips all provider price, volume, market-cap and derived-deviation values and adds the required "Powered by CoinPaprika" credit. No raw CoinPaprika snapshot is intentionally published by the revised writer.

Official sources:
- https://coinpaprika.com/api
- https://coinpaprika.com/terms-api
- https://coinpaprika.com/api/licensing

Iran/territorial eligibility is still NOT_VERIFIED. The API pages reviewed do not establish an explicit Iran permission or prohibition, and GitHub Actions runner reachability is not proof of a user's legal eligibility.
