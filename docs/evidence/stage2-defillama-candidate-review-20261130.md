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


## Coinranking — v2 candidate research (2026-11-30)

### Technical capability

Official Coinranking documentation confirms:
- The Free plan is a true $0/month tier, not a time-limited trial; it provides 5,000 API calls/month, one API key, 5 requests/second burst limit, no credit card, one-year historical range, and price updates every minute.
- The Free plan includes the Coins list and Coin Details endpoints. The coin list supports multiple `symbols[]` filters and returns each coin's UUID plus `coinMarketCapId`; the Coin Details endpoint returns `price`, `priceAt` (epoch seconds when price was calculated), `numberOfMarkets`, `numberOfExchanges`, and `coinMarketCapId`.
- The coin market-listings endpoint, exchange data, and all futures endpoints are Professional-only. Therefore this adapter is strictly a spot-price reference; it will not be used for OHLCV, funding, OI, or market-constituent overlap proof.
- Proposed request budget: one `/coins` mapping request plus nine `/coin/{uuid}` detail requests per 4-hour scan = 10 calls/scan, approximately 1,800 calls per 30-day month at six scans/day. One retry per request gives a 3,600-call worst-case scheduled budget, below 5,000. The adapter must cap retries at one, keep requests below 5/second, and fail closed on quota/auth errors.

Official documentation:
- Pricing: https://coinranking.com/api/pricing
- Coin list and external IDs: https://coinranking.com/api/documentation/coins/coins
- Coin details and `priceAt`: https://coinranking.com/api/documentation/coins/coin-details
- API Terms & Conditions: https://support.coinranking.com/article/131-api-terms-conditions

### Terms and territorial eligibility

The official API Terms (last updated 2026-05-05) state:
- API access requires an accurate registration, explicit acceptance of the API Terms, and formal acceptance by Coinranking; Coinranking may reject registration at its discretion.
- The license permits access, analysis, display, internal applications and reports. Data is primarily for internal use but may be shared publicly; resale requires prior written consent.
- The application must clearly identify Coinranking as the data source. Credentials are confidential and must be protected.
- The API user must comply with applicable laws. The reviewed API Terms contain no explicit Iran permission or explicit Iran exclusion; this does **not** establish legal eligibility or provider approval.
- No account has been created, no terms have been accepted on the user's behalf, and no API key has been created or stored.

Eligibility states:
- Provider operator independence from CoinPaprika: DISTINCT PROVIDER — VERIFIED.
- Underlying exchange-constituent overlap: NOT_VERIFIED (the free plan does not expose the markets/exchange-listing endpoints needed to calculate overlap).
- Iran / territorial eligibility: NOT_VERIFIED.
- Account registration and formal provider acceptance: REQUIRED / NOT_COMPLETED.
- Redistribution: INTERNAL USE PERMITTED; PUBLIC SHARING ALLOWED WITH ATTRIBUTION; RESALE PROHIBITED WITHOUT WRITTEN CONSENT.
- Production status: DISABLED until a legitimate free API key is issued to the project owner and the provider's eligibility/approval is established.

### Verified canonical mapping inputs

CoinMarketCap connector lookup independently returned the following exact numeric IDs and canonical names; the Coinranking coin-list response must match both `coinMarketCapId` and symbol before accepting a UUID:

| Canonical asset | Symbol | CoinMarketCap ID |
|---|---|---:|
| Bitcoin | BTC | 1 |
| Ethereum | ETH | 1027 |
| Solana | SOL | 5426 |
| BNB | BNB | 1839 |
| XRP | XRP | 52 |
| Dogecoin | DOGE | 74 |
| Cardano | ADA | 2010 |
| Chainlink | LINK | 1975 |
| Avalanche | AVAX | 5805 |

These IDs are mapping anchors only; they are not evidence that Coinranking currently returns all nine UUIDs or that the API key is eligible. Runtime mapping must verify the exact ID, symbol and canonical name; ambiguous/missing mappings become UNAVAILABLE.

### v2 design decision

Replace DefiLlama as the intended second live market-wide spot reference with Coinranking:
- DefiLlama remains disabled and is retained only as a rejected/unqualified v1 candidate because terms, territorial eligibility, redistribution and source overlap remain unverified.
- Coinranking is a separate market-data provider and has a documented $0 tier suitable for the planned spot-reference call budget.
- Coinranking will be an optional, key-gated adapter. Missing key, 401/403, quota exhaustion, stale `priceAt`, symbol/CMC-ID mismatch, or duplicate mapping must produce UNAVAILABLE/DEGRADED and must never block the primary L1 scan.
- The adapter will use Coinranking only for spot-price cross-checks. Derivatives fields remain sourced from independently tested public exchange adapters.
- The adapter will not be enabled in production merely because a key exists; provider approval, territorial eligibility, data-quality checks and fallback tests remain separate gates.

This is a v2 design change (provider eligibility and source-access assumption), not a claim that Stage 2 has passed. Stage 2 remains NOT ACCEPTED until the key-gated live integration, source independence review, field-level provenance/routing and L1/L2/L3 evidence succeed.
