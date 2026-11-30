# Stage 2 decoupling and Research Lab checkpoint — 2026-11-30

## Decision

The provider-federation gate and the quantitative research lane are separate acceptance domains.

- The production Stage 2 gate remains fail-closed and unchanged: two independent, fresh, license-eligible market-wide reference providers must overlap on all nine canonical assets, with field-level provenance and the remaining Stage 2 criteria. It is not valid to declare Stage 2 PASS with one provider.
- CoinMarketCap and Coinranking are optional provider candidates. Both are disabled by default in config/provider-policy.v1.json. Neither can be counted without actual authenticated access, fresh data, account eligibility and terms review. No user attestation is synthesized.
- The independent research lane uses only public OKX USDT-perpetual OHLCV for the nine pinned symbols. It does not consume CoinMarketCap, Coinranking, CoinPaprika, CoinMetrics or the provider-federation result. It cannot satisfy Stage 2 or promote strategies into production.

## Provider bottleneck diagnosis

| Condition | Classification | Disposition |
|---|---|---|
| Two independent eligible market-wide references across nine assets | Essential Stage 2 production criterion | Retained; no relaxation |
| CoinMarketCap API key/account eligibility | Optional provider-specific prerequisite | Disabled by default; does not block research |
| Coinranking API key/account eligibility | Optional provider-specific prerequisite | Disabled by default; does not block research |
| CoinPaprika personal-use scope | Provider-specific license constraint | Enabled; private internal use only, no raw data redistribution, attribution required |
| DefiLlama public-price API | Provider-specific license constraint | New optional keyless adapter; private non-commercial use only, no raw or derived price-deviation output; live nine-asset validation pending |
| CoinGecko excluded-country terms | Provider-specific eligibility | Hard-disabled; no request |
| CoinCap jurisdiction restriction | Provider-specific eligibility | Disabled |
| CoinLore automated-use terms ambiguity | Provider-specific eligibility | Disabled pending written permission |
| Marketlight | Derivatives-only candidate | Existing policy records OI/funding capability but coverage gaps and no futures OHLCV; not a substitute for spot market-wide reference |
| OptimistFi | Aggregated perpetual snapshot candidate | Terms/license unverified; no historical OHLCV; disabled for production |
| CoinMetrics Community | Alternative candidate discovered | Keyless community API; official docs describe a limited subset under CC BY-NC 4.0. Exact nine-asset market-data coverage, intraday freshness and regional eligibility are not verified; disabled and not counted |
| Binance Vision | Historical archive | Research-only under current repository terms review; not production fallback |

The code now treats provider enablement as independent opt-in configuration. A provider with enabled=false is represented as DISABLED_BY_POLICY and no request is issued. Missing credentials and unverified eligibility remain explicit. The two-provider Stage 2 production gate is intentionally not weakened.

## Research Lab implementation

Files:
- research/lab/preregistration.py — immutable pre-registration and SHA-256 integrity check.
- research/lab/data.py — public OKX 1H candles/history-candles collector; exact nine-asset check; duplicate, order, OHLC, volume, completeness, coverage and freshness validation.
- research/lab/signals.py — Ichimoku, 4H/1D confirmation, 7-day cross-sectional relative-strength rank, volume ratio, ATR, BTC EMA50/EMA200 regime and realized volatility. OKX candle OPEN timestamps are converted to CLOSE timestamps before higher-timeframe resampling; completed 4H/1D bars cannot leak into earlier 1H decisions.
- research/lab/backtest.py — fixed-rule 6m context / 2m test / 1m step walk-forward; next-bar open entry; preregistered ATR 1.5 stop / 2.25 target; stop-first resolution if both stop and target occur in one candle; 0.12% round-trip costs.
- research/lab/cli.py — preregister, fetch and run commands.
- tests/test_research_lab.py — deterministic unit tests.
- .github/workflows/research-lab-ci.yml — isolated deterministic CI.
- .github/workflows/research-lab-live.yml — manual/push-triggered historical live research run with 30-day evidence artifact retention.

## Research limits

- Research classification is RESEARCH_ONLY.
- OHLCV source is OKX public market data only. This is not a statement of account or production eligibility.
- Funding and open interest are not included in the research dataset and must remain UNAVAILABLE; reported returns are not fully net perpetual returns.
- Fixed 0.04% fee + 0.02% slippage per side = 0.12% round trip.
- ATR stop/target is a simplified OHLC intrabar model. If both stop and target are touched in one candle, stop is assumed first. No order-book, latency, liquidation, margin, or market-impact replay is claimed.
- Strategy parameters are pre-registered. The fixed Ichimoku/ATR constants are not tunable; tunable parameter count is three.
- Walk-forward test windows are deduplicated by symbol/timestamp; no test-window parameter fitting is performed.
- Results cannot change production strategy admission, Stage 2 status, or Stage 1 status.

## Current evidence status

- Research code has been committed to PR #195.
- A first CI run exposed two test-fixture defects (the tests did not supply all nine assets and used a three-row dataset that could not contain a 6m/2m walk-forward fold). The tests were corrected to enforce the actual nine-asset and OOS requirements.
- RESEARCH_ONLY deterministic CI passed at commit eb16a528ece17391520d25b1b19e0681ca59bb37. A later CI pass at commit 966fe5a94ca81855d34a5619371b9b2a5a65b298 also completed successfully.
- The V2 stateful workflow 46377737817 remained in its OKX historical fetch step for an extended period; it used the earlier implementation and is not accepted as final evidence. The fetcher has since been changed to bounded parallel acquisition with a shared global rate limiter. A new V2 run is required on the latest commit.
- The live provider run 46378080964 completed with PROVIDER_DISCOVERY_PARTIAL: CoinPaprika was fresh and parsed; CMC, Coinranking and CryptoRank were disabled; no second eligible provider existed; production universe selection_freeze remained NOT_VERIFIED.
- DefiLlama has been implemented as an optional public-price adapter and is undergoing C++ contract and live validation. No Stage 2 PASS is claimed.

## SLRP — Research lane (not Stage 2 acceptance)

STAGE RESEARCH — OKX NINE-ASSET QUANT LAB
├── Acceptance: immutable pre-registration; exact 9/9 real OKX OHLCV; data-quality PASS; deterministic tests; fixed-rule OOS report; explicit costs and funding limitation
├── v1 → FAIL → D2/D3/D4; one OOS Ichimoku trade, zero volume-gated trades, repeated one-bar entries, and incorrect Buy & Hold lifecycle
├── v2 → IMPLEMENTED → stateful position lifecycle, persistent MTF/EMA/RS/Donchian states, test-window Buy & Hold baseline, fixed 1/9 asset slots, stop/target and state exits
├── v3 → NOT_BUILT → R11; V2 must produce real evidence first
├── Active: V2; deterministic tests pass, exact-window live run must be restarted after fetcher optimization
└── Handoff: rerun V2 on exact V1 window; no Stage 2 promotion



## Optional market-wide alternative: CryptoRank

- Official Sandbox plan: $0, no card, 10,000 credits/month, 400 credits/day and 10 requests/minute.
- The documented v2 `/currencies` endpoint is available in Sandbox and returns symbol, name, price, market cap, 24h volume and `lastUpdated`.
- Adapter: `fetch_cryptorank`; required secret: `CRYPTORANK_API_KEY`.
- The adapter is disabled by default. Missing key returns `NOT_CONFIGURED` without an HTTP request.
- License: Sandbox is marked CC BY-NC-SA. Attribution and share-alike obligations apply; commercial use is not assumed.
- Iran/account eligibility is **NOT_VERIFIED**. The published restricted-country list located does not explicitly name Iran, but the terms contain a catch-all for jurisdictions where crypto content may be unlawful or restricted. Omission is not proof of eligibility.
- It is not counted toward Stage 2 until the key is issued, nine-asset identity/coverage and 15-minute freshness are live-tested, and the target-user/license eligibility checks are independently satisfied.

Official sources:
- https://cryptorank.io/public-api/pricing
- https://cryptorank.io/terms-and-conditions
- https://api.cryptorank.io/v2/documentation/


## Alternative-provider screening update

- **CryptoRank Sandbox:** Implemented as an optional C++ adapter. It is disabled by default and does not count toward Stage 2 until a real API key is available, live nine-asset identity/coverage and 15-minute freshness pass, and account/jurisdiction/license checks pass. The Sandbox license is CC BY-NC-SA, so non-commercial scope, attribution and share-alike obligations must be preserved.
- **Coin Metrics Community:** Retained as research-only. Its official Community Data documentation says granular Reference Rates are limited to the latest seven data points and Atlas Community has limited asset/30-day history. That does not establish the nine-asset market-wide price/market-cap/volume coverage and freshness required by Stage 2.
- **CoinCap / CoinLore:** Remain disabled under their current provider-policy restrictions; no HTTP reachability workaround is used.
- **Stage 2 remains blocked honestly:** the 2026-11-30 live evidence run 46378080964 had one fresh provider (CoinPaprika), one-source identity matches for all nine candidate assets, zero two-source matches, and the production universe was not frozen. DefiLlama has since been implemented as a second optional keyless spot-price candidate; it is not counted until the new live run validates all nine timestamps and identity matches. The production universe freeze remains NOT_VERIFIED. This is a local production-federation gate, not a dependency of the independent RESEARCH_ONLY OKX candle lab.

Official evidence: https://cryptorank.io/public-api/pricing ; https://cryptorank.io/terms-and-conditions ; https://github.com/coinmetrics/product-docs/blob/master/docs/packages/coin-metrics-community-data.md


## Additional provider terms screening

- **CoinPaprika:** The official API licence restricts keyless access to personal use, side projects, learning and prototypes; commercial use requires a paid plan and redistribution requires Enterprise. The project uses the feed only for private signal computation, does not publish raw ticker payloads, and retains the required attribution. Reviewed API terms do not explicitly list Iran; this is not a legal certification.
- **CoinCap:** Rejected for this project because its current terms exclude users residing or present in OFAC-sanctioned jurisdictions; the free tier does not override this restriction.
- **CCData/CryptoCompare:** Rejected because its API licence is internal-use oriented, restricts display/customer-product distribution without permission, contains embargoed-country restrictions, and requires a selected payment plan.
- **CoinAPI:** Rejected for the zero-cost requirement; its advertised initial credit is tied to a verified payment method and is not a recurring free tier.

Official sources: https://coinpaprika.com/terms-api ; https://coinpaprika.com/api/licensing ; https://coincap.io/terms-of-service ; https://www.cryptocompare.com/api-licence-agreement ; https://www.coinapi.io/products/market-data-api/faq


## Additional independent-source screening (2026-11-30)

- **DIA Free Crypto API:** technically attractive for research: official page says no API key/registration, 3,000+ tokens and direct trade sourcing from 100+ CEX/DEX sources. However, the same page says the free API is for testing/exploration and a dedicated feed is needed for going live. Its Terms also restrict commercial API use and reserve rights over derivative works and systematic storage. It is therefore not counted as a production-eligible reference provider; no adapter was activated.
- **CoinStats API:** advertises a free tier, but its official API Terms expressly prohibit use by persons/entities in sanctioned countries and state that users must not be located in a country subject to U.S. embargo or designated as terrorist-supporting. It is excluded; the free credit allowance does not override the terms.
- **Pyth:** public feed discovery is unauthenticated, but the current official API reference requires an API key for latest price updates. It is not treated as a zero-cost keyless provider.
- **RedStone:** provides on-chain oracle feeds, but no verified free off-chain reference API suitable for this project was found. Its site terms prohibit automated site access and systematic data retrieval; no scraping or site automation is used.

Official sources: https://www.diadata.org/free-crypto-api/ ; https://www.diadata.org/terms-conditions/ ; https://openapi.coinstats.app/terms ; https://docs.pyth.network/api-reference ; https://www.redstone.finance/terms-of-use


## DefiLlama optional adapter — 2026-11-30

- Added \`defillama\` as an independently configurable provider in \`config/provider-policy.v1.json\`.
- Adapter uses the official keyless endpoint \`https://coins.llama.fi/prices/current/{coins}\` for the nine registered canonical asset IDs. This is a DefiLlama provider endpoint; CoinGecko itself remains hard-disabled and receives no request.
- Parsed fields are price, source timestamp and symbol identity. Each asset must match its expected symbol and be no older than 15 minutes.
- The provider is scoped to private, personal, non-commercial internal analysis. No raw DefiLlama prices or derived price-difference values are emitted in provider artifacts. Live evidence records only provider status, asset identity coverage, pair identity and route status.
- The reviewed DefiLlama terms grant a revocable, non-transferable license for personal non-commercial use and prohibit republishing data without permission. No explicit country exclusion was found in the reviewed terms; local compliance is not certified.
- DefiLlama is a candidate, not yet a Stage 2 PASS. It must pass live 9/9 identity and freshness validation alongside CoinPaprika. The production-universe selection freeze is still NOT_VERIFIED.

Official sources:
- https://api-docs.defillama.com/
- https://defillama.com/terms
- https://github.com/DefiLlama/api-docs/blob/main/llms-free.txt


## DefiLlama upstream-independence review (2026-11-30)

- DefiLlama's official public price API is keyless, and its published terms limit use to personal/non-commercial purposes and prohibit raw-data republication. The project keeps the adapter private and does not emit raw DefiLlama prices to Telegram or public artifacts.
- DefiLlama's general methodology says almost all tokens are priced using CoinGecko API in the context of TVL valuation; that statement does not establish the upstream source for the separate `/prices/current` endpoint. The API docs for that endpoint do not disclose per-asset upstream provenance. Since CoinGecko is separately excluded by this project's provider policy, independence for the nine-asset universe remains unverified.
- Therefore DefiLlama remains enabled for private research cross-checks but production_eligible=false. It must not count toward the second independent-provider requirement unless per-asset upstream provenance is verified for all nine assets and is demonstrably independent of excluded sources.
- This is a source-independence restriction, not a claim that DefiLlama's API is unavailable or that its terms prohibit private non-commercial use.

Official evidence:
- API docs: https://api-docs.defillama.com/
- Terms: https://defillama.com/terms
- Methodology: https://docs.llama.fi/
- Price-source requirements: https://docs.llama.fi/list-your-project/how-to-request-token-pricing


## L1/L2 contract bottleneck found and corrected

The Stage1 live run on the PR branch produced the exact failure `market_wide_provider_federation_contract_invalid`. The C++ L1/L2 contract had hard-coded exactly four market-wide provider IDs (CoinMarketCap, CoinGecko, Coinranking, CoinPaprika), while the actual provider discovery artifact emitted six adapters (adding CryptoRank and DefiLlama). It also required an OKX futures-venue eligibility row and a fixed two-provider reference set. This was an implementation defect, not evidence that the underlying data or research work was impossible.

The contract is now provider-count agnostic (bounded at 16), validates provider IDs for uniqueness and route membership rather than a hard-coded allowlist, no longer requires OKX as a futures venue, and accepts optional legacy CoinPaprika/OKX reference snapshots. The top-level federation status now mirrors the nested discovery result. A partial federation remains BLOCKED for production admission, but it no longer prevents L2 from emitting the nine C10 states as MARKET_DATA_DEGRADED. The full production gate remains unchanged: two fresh, license-eligible independent providers, all nine asset matches/routes, and a frozen production universe.
