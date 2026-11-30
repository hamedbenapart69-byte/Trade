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
| DefiLlama public-price API | Upstream independence failure | Rejected for production: official methodology says almost all tokens are priced using CoinGecko's API; adapter disabled and cannot count as an independent source |
| CoinGecko excluded-country terms | Provider-specific eligibility | Hard-disabled; no request |
| CoinCap jurisdiction restriction | Provider-specific eligibility | Disabled |
| CoinLore automated-use terms ambiguity | Provider-specific eligibility | Disabled pending written permission |
| Marketlight | Derivatives-only candidate | Existing policy records OI/funding capability but coverage gaps and no futures OHLCV; not a substitute for spot market-wide reference |
| OptimistFi | Aggregated perpetual snapshot candidate | Terms/license unverified; no historical OHLCV; disabled for production |
| CoinMetrics Community | Technical coverage verified; eligibility unresolved | Bounded live probe returned fresh reference rates for all 9 assets; CC BY-NC 4.0 is non-commercial and attribution-required, while the API Terms of Service reference broader Master Terms listing Iran. Applicability to Community API is unresolved; disabled after one probe and not counted |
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
- The latest live provider run 46380738366 verified the frozen production universe. CoinPaprika was fresh and eligible. CoinMetrics Community was fresh for all 9 assets but remained ineligible because license/region scope is unresolved. CMC, Coinranking, CryptoRank and DefiLlama were excluded. Exactly one provider counts; Stage 2 remains blocked.
- CoinMetrics is now disabled after its bounded probe; C++ tests assert it receives no request. DefiLlama has no runtime adapter and is excluded due upstream CoinGecko dependence. No Stage 2 PASS is claimed.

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
- **Stage 2 remains blocked honestly:** the latest live evidence run 46380738366 verified the production universe as FROZEN and found two technically live sources, but only CoinPaprika was production-eligible. CoinMetrics Community returned fresh reference rates for all nine assets but is disabled because the applicability of its broader Master Terms and regional restrictions to the Community API is unresolved. DefiLlama is excluded due upstream CoinGecko dependence. The remaining blocker is one additional independent provider with verified license and regional eligibility. This is a local production-federation gate, not a dependency of the independent RESEARCH_ONLY OKX candle lab.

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


## DefiLlama provider screening — 2026-11-30

- The official keyless price endpoint and terms were reviewed, but the source was rejected for Stage 2 provider independence.
- DefiLlama's official methodology states that almost all tokens are priced using CoinGecko's API. Since CoinGecko is excluded for the target jurisdiction, DefiLlama cannot be used as a workaround or counted as an independent second source for this nine-asset universe.
- The C++ parser remains isolated for deterministic schema/freshness tests. Runtime policy sets \`enabled=false\` and \`production_eligible=false\`; the live pipeline must return \`DISABLED_BY_POLICY\` with zero requests.
- The test suite verifies that a DefiLlama fixture cannot upgrade CoinPaprika's single-source route to \`REAL_MULTI_SOURCE\`.

Official sources:
- https://docs.llama.fi/ (DefiLlama methodology)
- https://api-docs.defillama.com/
- https://defillama.com/terms


## Coin Metrics Community Reference Rates — bounded research probe (2026-11-30)

The provider policy now enables a single keyless Community API request per four-hour run for a research-only probe of ReferenceRateUSD at 1m granularity across BTC, ETH, SOL, BNB, XRP, DOGE, ADA, LINK and AVAX. The C++ adapter selects the newest observation per asset and independently rejects missing or older-than-15-minute observations.

This does not promote Coin Metrics to production. The Community dataset is licensed CC BY-NC 4.0 and requires attribution; raw data must not be republished. The 2025 Master Terms list Iran among sanctioned jurisdictions for services supplied under an Order Form, while the applicability of those Master Terms to the no-key Community API is not established from the reviewed material. Accordingly, regional eligibility remains NOT_VERIFIED and the provider is explicitly production-ineligible until the exact nine-asset coverage, freshness, attribution workflow and applicable terms scope are verified.

Official sources:
- Community API: https://community-api.coinmetrics.io/v4
- API documentation: https://docs.coinmetrics.io/
- Community data package: https://github.com/coinmetrics/product-docs/blob/master/docs/packages/coin-metrics-community-data.md
- CC BY-NC 4.0: https://creativecommons.org/licenses/by-nc/4.0/
- Master Terms: https://coinmetrics.io/terms-and-conditions/


## Owner-approved production universe freeze — 2026-11-30

- The exact nine assets in \`config/universe.json\` were frozen as a fixed owner-selected list, not a top-nine market-cap or liquidity ranking.
- Owner approval reference: \`OWNER_INSTRUCTION_2026-11-28\`.
- Rule version: \`OWNER_APPROVED_FIXED_NINE_V1\`.
- Evidence file: \`docs/evidence/owner-approved-nine-asset-universe-v1.json\`.
- Evidence SHA256: \`7b07ad3b4f5ad11bcde1c5d75a2cfce7209164cc7a88c1cd104fda98c72cbd5f\`.
- Both the C++ production market pipeline and provider-federation probe now verify the evidence file hash, exact asset list, owner approval reference, rule version, timestamp and exclusions before accepting \`FROZEN\`.
- The selection record explicitly states that no dynamic ranking is asserted and future additions/removals require a new owner-approved version.

## Later research checkpoint — V3, PBO and DSR

- V3 BTC-regime restriction completed in workflow `46422564564` and failed: 1,721 OOS trades, PF 0.9666, mean net return -0.0280%/trade, MaxDD -18.73%, Sharpe -0.2608. PF and drawdown improved relative to V2, but expectancy remained negative. See `innovation-4-regime-restriction-20261130.md`.
- Innovation 5 CSCV PBO rerun completed in workflow `46408777030`: PBO 0.1548 perpetual and 0.1310 spot, both below 0.50; both registered market-specific research gates passed. This did not establish provider independence because both markets use OKX.
- Family-local DSR completed in workflow `46424764101`: DSR probability 0.3622 perpetual and 0.3781 spot, both below the preregistered 0.95 diagnostic threshold. Observed Sharpe does not clear the expected-maximum Sharpe threshold with 95% confidence. DSR scope is six Innovation 5 candidates only, not project-global.
- Brier remains `UNAVAILABLE_NOT_CALIBRATED`; 2-year funding and market-impact replay remain unavailable. No strategy promotion or production signals are enabled.

## Coinranking provider diagnostic preparation

- GitHub Actions secret-presence check confirmed `COINRANKING_API_KEY_PRESENT=true`; the secret value was never read or printed. CMC, CryptoRank, LiveCoinWatch and Mobula key presence were also checked as booleans only.
- Coinranking API terms and current Free plan were reviewed: private internal analysis/internal applications are permitted subject to attribution and no resale/raw-data redistribution; Free tier documents 5,000 requests/month and 5 requests/second. No explicit Iran/country exclusion text was found in the reviewed Coinranking terms; this is not a legal certification.
- Owner authorization for private internal-use provider diagnostics was received on 2026-11-30. Coinranking is configured as `diagnostic_enabled=true`, `enabled=false`, `production_eligible=false`. The API key will be used only for a live technical/quality probe; it is not yet counted toward Stage 2.
- Coinranking identity matching was decoupled from CoinMarketCap IDs: the adapter now resolves exact canonical symbol + canonical name and fails closed on ambiguous matches. CoinMarketCap remains disabled.
- Provider probing now separates diagnostic access from production eligibility. A diagnostic-only provider can be queried and quality-validated without being counted as a production-eligible reference.
- The next live provider gate run `46425774323` is in progress at this checkpoint. Stage 2 remains unpassed until the live probe proves fresh 9/9 coverage, independent agreement with CoinPaprika, quota compliance and production eligibility.
## Superseding provider-federation result — Stage 2 PASS

- Live gate workflow `46427491210` passed with `TWO_FRESH_LICENSE_ELIGIBLE_PROVIDERS_FULL_NINE_ASSET_MATCH`.
- CoinPaprika and Coinranking both returned HTTP 200 and FRESH status; Coinranking covered 9/9 canonical assets, CoinPaprika returned 2,000 tickers.
- Two production-eligible fresh providers, 9/9 identity matches and 9/9 `REAL_MULTI_SOURCE` routes were verified.
- Observed price differences ranged from 9.82 to 20.89 bps and remain `OBSERVED_NOT_CALIBRATED`; this gate does not claim a calibrated price-deviation tolerance.
- Coinranking's free-tier budget is 3,720 worst-case calls per 31 days against 5,000 available; 1,280 headroom. Attribution is implemented in the web app and provider evidence.
- Stage 2 provider-federation acceptance is now PASS. CoinMarketCap remains disabled and optional; Coinranking is the second source, so no CMC account/eligibility confirmation is required.
- The research strategy Honest Stop remains in force: Stage 2 passing does not change the V3 failure or the Innovation 5 family-local DSR below 0.95.
- Handoff: begin Stage 3 (NSS) validation under its unchanged SLRP and acceptance criteria.