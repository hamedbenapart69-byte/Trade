# Provider alternatives screening — 2026-11-30

## Production gate safety

Production provider activation now requires all of:
1. `enabled=true`
2. `production_eligible=true`
3. a non-empty reviewed `license_status` with no UNVERIFIED / NOT_VERIFIED / PENDING / BLOCKED marker
4. a non-empty reviewed `regional_eligibility_status` with no UNVERIFIED / NOT_VERIFIED / PENDING / BLOCKED marker

The same decision is propagated to `ProviderSnapshot.production_eligible`. Missing or unresolved evidence fails closed. Merely toggling `enabled` cannot activate a provider. CoinPaprika remains the only currently enabled and reviewed market-wide reference provider. CoinMarketCap and Coinranking remain disabled; no user attestation is stored or fabricated.

## LiveCoinWatch — strongest new market-wide candidate

Official sources:
- API docs: https://livecoinwatch.github.io/lcw-api-docs/
- Terms: https://www.livecoinwatch.com/legal/terms

Evidence from official docs:
- `POST /coins/single/history` returns timestamped historical observations, including rate, market capitalization and 24-hour volume.
- The single-coin endpoint is described as an aggregate across exchanges/markets/pairs.
- Free API access requires an API key; documented free allowance is 10,000 credits/day.
- Terms require attribution when used in a website/application and state that access may not be lawful in certain countries. No Iran-specific eligibility conclusion is made.

Engineering implementation:
- Added C++ POST transport, history parser, nine-symbol fetch adapter, provider circuit breaker and timestamp freshness gate.
- 1-second spacing between calls respects the documented 1 request/second free-tier limit.
- Expected 54 calls/day (9 assets × 6 runs/day); conservative two-attempt budget is 108/day, below 10,000.
- Parser fixture tests verify identity, timestamp and market fields.
- Adapter is disabled by default and excluded from production because no API key is configured and regional eligibility is unverified.
- It cannot count toward Stage 2 until a key is legitimately available, current terms/jurisdiction review is complete, and live freshness/coverage is demonstrated.

## Mobula — research cross-check only

Official sources:
- API docs: https://docs.mobula.io/rest-api-reference/endpoint/asset-details
- Pricing: https://docs.mobula.io/pricing

The current Free plan is documented as 10,000 credits/month at 1 RPS and production access requires a free API key. Asset details expose priceUSD and marketCapUSD, with token-level volume fields. The documented volume scope is not yet established as a comparable global CEX+DEX total. No current official API terms page or Iran-specific eligibility determination was verified. It is disabled and does not count toward the market-wide gate.

## CoinMarketCap — keyless evaluation endpoint is not a production substitute

Official sources:
- API pricing / Keyless Public API FAQ: https://coinmarketcap.com/api/pricing/
- Personal API User Agreement: https://pro.coinmarketcap.com/user-agreement-personal/

Findings:
- CoinMarketCap documents a curated Keyless Public API subset with no signup or API key, but says it is rate-limited, has a fixed endpoint subset, and directs production use to an authenticated Free Basic key or paid plan.
- The Personal API User Agreement requires a CMC Personal Account and limits the service to personal use. It prohibits sharing API keys, making content available to third parties, and redistribution or other exploitation outside the stated personal-use licence.
- The project has no authenticated CMC key and no account eligibility verification. The keyless endpoint previously returned HTTP 429 in diagnostic probing and is not polled in production.

Decision: keep CoinMarketCap disabled for production federation. The keyless endpoint may be considered only for bounded evaluation research; it does not satisfy a stable production reference-provider requirement. No account eligibility or legal attestation is made on the user's behalf.

## CoinLore — technically attractive, terms conflict unresolved

Official sources:
- API documentation: https://www.coinlore.com/cryptocurrency-data-api/terms
- Terms of Use: https://dev.coinlore.com/terms-of-use
- Methodology: https://coinlore.com/methodology

Technical evidence:
- Keyless public API; documented tickers, individual ticker, market lists, exchange markets, and 365-day daily OHLCV.
- Ticker response includes a server generation timestamp in `info.time`; per-asset exchange-market records expose a last-update timestamp.
- Methodology says prices and 24-hour volume are aggregated from included markets and describes normalization and data-quality filtering.

Eligibility finding:
- The API documentation describes use by developers, traders, researchers and businesses, but the official Terms of Use prohibit automated bots/data mining/scraping and prohibit copying, redistribution or commercial use without express written consent.
- The API documentation does not clearly publish a separate API data licence that overrides those restrictions. This is a material scope ambiguity, not a grant of permission.
- No Iran-specific eligibility determination was found in the reviewed official material.

Decision: `DISABLED_TERMS_SCOPE_UNRESOLVED`. Do not issue automated API requests or count CoinLore toward Stage 2 until the provider confirms in writing that scheduled server-side API polling for private derived signals is permitted for this use and jurisdiction. Keyless HTTP reachability, if later observed, would not resolve the licence question.

## Other screened providers

- CoinGecko: disabled under its published excluded-country terms.
- CoinCap: disabled under its OFAC-sanctioned-jurisdiction restriction.
- CCData/CryptoCompare: rejected for this project due to embargoed-country, internal-use/display restrictions and payment-plan requirements.
- CoinAPI: rejected for zero-cost because the advertised initial credit requires a verified payment method and is not a recurring free tier.
- CoinMetrics Community: disabled; master terms/jurisdiction scope remains unresolved.
- CryptoRank: disabled; account/API eligibility and jurisdiction scope remain unresolved.
- DefiLlama: disabled; no explicit country exclusion found in reviewed API terms, but local compliance and field scope remain unresolved.

## Gate status

The provider architecture is no longer hard-coded to CoinMarketCap/Coinranking. Optional providers are independently configurable, but unverified sources cannot execute. LiveCoinWatch is implemented as a disabled candidate. Stage 2 remains BLOCKED on the evidence requirement for a second eligible, fresh, independent market-wide provider. This is a narrow provider-evidence blocker, not a blocker for RESEARCH_ONLY experiments.


## Independent official-terms recheck — 2026-11-30

- **Bybit public exchange API:** rejected as a provider candidate for this owner-context deployment. Bybit's official restricted-country notice explicitly lists Iran among excluded jurisdictions. This is a provider-terms screen, not a statement about API reachability. Source: https://www.bybit.com/en/help-center/article/Service-Restricted-Countries
- **Kraken public market data:** rejected as a candidate for this owner-context deployment. Kraken's current Global Terms of Service eligibility section includes Iran among sanctioned/embargoed jurisdictions; its support page also lists Iran among prohibited regions. Sources: https://www.kraken.com/legal/global-terms ; https://support.kraken.com/articles/where-is-kraken-licensed-or-regulated
- **DefiLlama:** official Terms of Use cover its official public APIs, grant a personal/non-commercial licence, prohibit republishing and reselling data, and place local-compliance responsibility on the user. Although the API is public and keyless, the reviewed /prices/current endpoint identifies token IDs but does not establish per-asset upstream market provenance in the payload used by this probe. It therefore remains a non-counting cross-check, not an independent Stage 2 reference provider. Source: https://defillama.com/terms
- **CoinPaprika:** current official licensing states that Keyless access is for personal use, side projects, learning and prototypes; commercial use requires a paid plan, and customer-facing redistribution requires Enterprise. Its official API plan documents 20,000 free calls/month per IP and up to 10 requests/second. The project restricts use to private owner-only derived signals, does not redistribute raw ticker payloads, and includes required attribution. This is a narrow documented usage scope, not a legal opinion or jurisdictional certification. Sources: https://coinpaprika.com/api/licensing ; https://coinpaprika.com/terms-api ; https://coinpaprika.com/api
- **CoinMetrics Community:** remains disabled. Official documentation confirms ReferenceRateUSD coverage for more than 500 assets and frequencies including 1h, but current master terms define Iran as a sanctioned jurisdiction. The Community API-specific scope relative to those master terms is not resolved; do not count it until that scope is established. Sources: https://docs.coinmetrics.io/tutorials-and-examples/tutorials/comparing-stablecoin-prices-using-different-pricing-methods ; https://coinmetrics.io/wp-content/uploads/2025/01/Master-Terms-Jan-6-2025.pdf

The above rejects Bybit and Kraken rather than attempting to route around explicit exclusions. It also preserves the distinction between public HTTP reachability, data availability, contractual licence scope, and regional eligibility.


## Latest live-gate evidence after schema repair

- Workflow run: 46403599366
- JSON Schema validation: PASS (the LiveCoinWatch daily-credit quota object now validates).
- Discovery status: PROVIDER_DISCOVERY_PARTIAL.
- Live parsed providers: 1.
- Fresh, license-eligible production providers: 1.
- Matched assets: 0/9; real multi-source price routes: 0/9.
- CoinPaprika: HTTP 200, 2,000 tickers returned, one live source; this is not a two-source confirmation.
- CoinMarketCap and Coinranking: disabled; no account eligibility was asserted.
- Bybit/Kraken: rejected by official jurisdiction restrictions.
- Remaining enabled alternatives: none with the required combination of legitimate access, verified licence scope, regional eligibility, freshness, and nine-asset independent coverage.

Diagnosis: D1/D2 provider coverage and eligibility evidence is incomplete, not a schema defect. The schema failure from earlier run 46387446946 has been repaired and the latest artifact passes schema validation. Stage 2 correctly remains FAIL until a second eligible independent source covers all nine assets.


- **KuCoin public market-data API:** rejected for this project's provider federation despite its keyless public endpoints. KuCoin's official API terms grant API use solely for trading through the user's KuCoin account and prohibit other commercial use of API data. This project deliberately has no exchange trading account, no exchange API keys, and no order execution; therefore the API licence does not fit the architecture. Public endpoint visibility and api-permission=NULL do not override the API licence. Sources: https://www.kucoin.com/support/47185419968068 ; https://www.kucoin.com/docs-new/rest/futures-trading/market-data/get-all-tickers ; https://www.kucoin.com/docs-new/rest/spot-trading/market-data/get-all-tickers
- **Coinbase public market data:** rejected for this owner-context deployment because Coinbase's official prohibited-regions guidance denies access in jurisdictions subject to its sanctions programmes, and its sanctions material explicitly includes Iran. Sources: https://help.coinbase.com/en/coinbase/managing-my-account/other/prohibited-regions ; https://static-assets.coinbase.com/user_agreements/cbsg_cbpl_user_agreement_dated_01_2020.pdf

The KuCoin rejection is architectural as well as contractual: this project cannot satisfy a provider's API licence by creating or connecting an exchange trading account, because that would violate the project's read-only/no-exchange-account boundary.


## Latest live-gate evidence — 2026-11-30 11:06 UTC

- Workflow run: 46405899060
- Artifact: 15370459992 (v21-provider-federation-live-evidence)
- C++ configure/build: PASS.
- Provider policy JSON Schema: PASS.
- Provider discovery JSON Schema: PASS.
- Live parsed providers: 1 (CoinPaprika HTTP 200; 2,000 tickers; FRESH).
- Eligible fresh providers under the current private-use policy: 1.
- Matched two-provider assets: 0/9.
- Matched multi-source price routes: 0/9.
- All nine canonical assets have one CoinPaprika single-source route only; no independent pair is established.
- CoinMarketCap and Coinranking: disabled by policy; zero requests; no account or legal eligibility attestation.
- CoinGecko: disabled by published excluded-country terms.
- CoinMetrics Community, CryptoRank, LiveCoinWatch, DefiLlama: disabled; their licence/account/jurisdiction/provenance conditions remain unresolved or non-production.
- Stage 2 gate: FAIL, correctly. No threshold was relaxed.

The current live probe confirms that the architecture is no longer hard-locked to CMC/Coinranking, but no second qualifying provider has emerged. The failure is narrowly evidenced as a missing second independent, fresh, license-eligible provider across the exact nine assets—not a build, schema, or provider-configuration defect.


## Derivatives aggregator candidates — not qualifying Stage 2 price references

- **Marketlight** — public keyless API, CC BY 4.0 with attribution. Official API documentation: https://marketlight.ai/developers ; licence: https://creativecommons.org/licenses/by/4.0/ . It supplies OI and funding fields, not OHLCV, futures close price or futures volume. Observed coverage: 9/9 assets technically reachable; daily OI 90 days; hourly OI 6.9583 days; funding 29.3333 days, below the 30-day requirement. Regional eligibility remains unverified. Therefore it is useful as a research/engineering derivatives reference only; it cannot be counted as a second spot-price provider or promoted to production.
- **OptimistFi** — public keyless current aggregated perpetual snapshots were technically reachable for 9/9 assets. Fields include current aggregated perpetual price, rolling 24h volume, current OI, hourly funding and venue count. It has no historical OHLCV, daily close or historical volume series. No public data licence/terms were verified and regional eligibility is unverified. Therefore it remains RESEARCH_AND_ENGINEERING_ONLY; do not redistribute its data or count it in the production provider gate.

These two candidates are not interchangeable: Marketlight is a documented derivatives OI/funding source with insufficient funding/hourly-OI history; OptimistFi is a current snapshot source with unresolved terms and no historical OHLCV. Neither cures the missing second eligible market-wide reference provider.

## Owner authorization and Coinranking diagnostic reclassification — 2026-11-30

- Owner authorization for private internal-use diagnostics: GRANTED by the project owner in this conversation on 2026-11-30. This is not a legal attestation or provider eligibility declaration.
- GitHub Actions secret-presence check: `COINRANKING_API_KEY_PRESENT=true`; `CMC_PRO_API_KEY_PRESENT=true`. Secret values were not read, printed, or copied. `CRYPTORANK_API_KEY`, `LIVECOINWATCH_API_KEY`, and `MOBULA_API_KEY` were absent.
- Coinranking API Terms (updated 2026-05-05) and official pricing/rate-limit pages were reviewed. The API terms describe internal analysis and internal applications as permitted use, prohibit resale/raw-data redistribution, and require attribution. No explicit Iran/country exclusion text was found in the reviewed Coinranking terms. This is not a legal certification; applicable-law compliance remains with the account holder.
- Official Free plan: $0/month, 5,000 requests/month, 5 requests/second, maximum 100 results per request, no credit card required. The existing adapter budget is 10 requests per scan (one 100-coin list plus nine coin-detail timestamps), six scans/day, 31 days, and two attempts/request: 3,720 worst-case monthly requests, leaving 1,280 requests of headroom. The budget assumes one request consumes one quota unit; live usage headers must be monitored.
- Coinranking is now `diagnostic_enabled=true`, `enabled=false`, `production_eligible=false`. It can be queried for one bounded technical/quality probe but is not counted toward Stage 2 until a separate production-eligibility decision.
- Coinranking identity resolution no longer uses CoinMarketCap numeric IDs. The adapter matches exact canonical symbol + canonical name and fails closed on ambiguity. CMC remains optional and is not a runtime dependency.
- The probe code now separates diagnostic access from production eligibility. Explicit provider/legal blocks prevent even diagnostic probing; diagnostic-only sources cannot enter production routes.
- CoinMarketCap remains disabled. Its account key is present, but the reviewed CMC Pro API agreement contains OFAC-related prohibited-use language and the Keyless Public API is limited to prototype/evaluation/one-off use. Owner authorization cannot override provider terms or sanctions restrictions. The one-off keyless endpoint diagnostic returned HTTP 500 and is not counted as a source.
- CoinPaprika remains the only production-eligible market-wide source until Coinranking completes live identity/freshness/coverage checks and is explicitly promoted. Stage 2 remains unpassed.
## Superseding live result — Coinranking promoted after 9/9 validation

- Stage 2 provider-federation workflow: `46427491210` — PASS.
- Artifact: `15383160905`; ZIP SHA-256 `c77b0e78cf089bfcc77737d78de39de0ae0749dc885abeedf3d3b99c1592c42e`.
- Coinranking: HTTP 200, `LIVE_RESPONSE_PARSED`, `FRESH`, 9/9 canonical assets, 10 requests, no errors.
- CoinPaprika: HTTP 200, `LIVE_RESPONSE_PARSED`, `FRESH`, 2,000 tickers.
- Cross-provider identity matches: 9/9; production-eligible fresh providers: 2; multi-source routes: 9/9.
- Observed price differences: 9.82–20.89 bps across the nine assets. Each remains `OBSERVED_NOT_CALIBRATED`; no unregistered tolerance is claimed.
- Coinranking quota: 5,000 free requests/month; worst-case scheduled budget 3,720 per 31 days including two attempts/request; 1,280 headroom. The live run used 10 requests.
- Coinranking policy is now `enabled=true`, `production_eligible=true`, `diagnostic_enabled=false`, with private internal-use scope, no raw-data redistribution and attribution required.
- Web application footer and provider-federation evidence now attribute CoinPaprika and Coinranking.
- Stage 2 provider-federation acceptance is PASS. This is a provider/data-reference gate only; it is not a trading-performance result.
- CoinMarketCap remains disabled and is not needed. Its configured key was not used; no personal eligibility declaration was made. CoinGecko remains disabled under its excluded-country terms.