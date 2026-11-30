# Stage 2 Provider Federation — Live Gate Evidence

## Latest passing run — 2026-11-30

- Workflow run: `46427491210`
- Artifact: `15383160905` (`v21-provider-federation-live-evidence`)
- Downloaded ZIP SHA-256: `c77b0e78cf089bfcc77737d78de39de0ae0749dc885abeedf3d3b99c1592c42e`
- Classification: production provider-federation gate; no trading account or order endpoint used.
- Outcome: **PASS — `TWO_FRESH_LICENSE_ELIGIBLE_PROVIDERS_FULL_NINE_ASSET_MATCH`**

### Measured result

| Field | Observed |
|---|---:|
| Live providers | 2 |
| Fresh production-eligible providers | 2 |
| Matched assets | 9/9 |
| Matched two-provider price routes | 9/9 |
| Frozen production universe | 9 assets |
| Coinranking | HTTP 200; FRESH; 9 tickers; 10 requests |
| CoinPaprika | HTTP 200; FRESH; 2,000 tickers |

Both providers independently resolved BTC, ETH, SOL, BNB, XRP, DOGE, ADA, LINK and AVAX. All nine routes are `REAL_MULTI_SOURCE`; the recorded independence basis is `DISTINCT_PROVIDER_ORGANIZATIONS_AND_AGGREGATION_PIPELINES; UPSTREAM_EXCHANGE_OVERLAP_POSSIBLE`.

### Observed cross-provider price differences

| Asset | Absolute difference |
|---|---:|
| BTC | 19.90 bps |
| ETH | 13.61 bps |
| SOL | 9.82 bps |
| BNB | 12.42 bps |
| XRP | 13.99 bps |
| DOGE | 18.76 bps |
| ADA | 10.47 bps |
| LINK | 20.89 bps |
| AVAX | 17.55 bps |

All differences are labeled `OBSERVED_NOT_CALIBRATED`. The Stage 2 gate validates independent source coverage, eligibility and freshness; it does not claim that these differences meet a statistically calibrated tolerance. Upstream exchange overlap remains possible.

### Coinranking authorization, license and quota

- Owner authorization for private internal use: GRANTED on 2026-11-30.
- `COINRANKING_API_KEY` presence was confirmed in GitHub Actions without reading or printing its value; the live API request authenticated successfully.
- Reviewed Coinranking API terms permit internal analysis/internal applications subject to attribution and no raw-data resale/redistribution. No explicit Iran/country exclusion text was found in the reviewed terms; this is not a legal certification and applicable-law compliance remains with the account holder.
- Free plan: 5,000 requests/month, 5 requests/second, no credit card. The adapter uses 10 requests per scan; six scans/day over 31 days with two attempts/request yield a worst-case 3,720 calls/month and 1,280 calls of headroom. The live run used 10 requests and reported `within_free_quota=true`.
- Coinranking is now production-eligible for private internal reference use. Attribution is present in the provider evidence and web application; raw provider ticker data is not redistributed.
- CoinMarketCap remains disabled despite a key being present; no CMC request was issued. Its account key does not resolve the OFAC-related prohibited-use language or target-jurisdiction applicability. CMC is optional and not required for Stage 2.

### Stage 2 decision

**Stage 2 provider-federation acceptance: PASS.** The unchanged requirement for two independent live-tested market-wide reference sources is met by CoinPaprika and Coinranking with fresh 9/9 coverage. No gate threshold was relaxed.

This pass does not validate a trading edge, futures OHLCV, funding, open interest, order-book depth, execution quality, or the later strategy/performance stages. Market-wide spot references are not perpetual contract prices.

---

## Historical baseline failure — 2026-11-30
- Workflow run: `46405899060`
- Artifact: `15370459992` (`v21-provider-federation-live-evidence`)
- Classification: production provider-federation gate; result is not a research-lab gate.
- Outcome: `FAIL / PROVIDER_DISCOVERY_PARTIAL`

## Measured result

| Field | Observed |
|---|---:|
| Live providers | 1 |
| Fresh production-eligible providers | 1 |
| Matched assets | 0 |
| Matched two-provider price routes | 0 |
| Frozen production universe | 9 assets |
| Provider-pair independence | NOT_ESTABLISHED |

All nine assets had only one eligible source identity match. Every field route was `REAL_SINGLE_SOURCE`, with `eligible_provider_count=1` and `independence_basis=NOT_ESTABLISHED`. Price deviation between independent providers was therefore `UNAVAILABLE`.

## Provider disposition

- **CoinPaprika:** sole fresh production-eligible source in this run; HTTP 200; personal-use-only scope; raw ticker payloads are not redistributed.
- **CoinMarketCap:** disabled by policy; account eligibility pending; zero requests attempted.
- **Coinranking:** disabled by policy; account eligibility pending; zero requests attempted.
- **CoinGecko:** disabled by provider terms; zero requests attempted.
- **Coin Metrics Community:** research-only candidate under CC BY-NC 4.0; not production eligible and not counted in the provider pair.
- **LiveCoinWatch:** candidate disabled pending account and regional validation.
- **Mobula:** research cross-check only; disabled because its token-level volume scope is not established as comparable global market volume and terms/jurisdiction remain unverified.
- **CoinLore:** disabled because official API documentation and Terms of Use do not establish a compatible licence for scheduled automated polling; written clarification is required.

## Engineering interpretation

This is a provider-federation-specific Stage 2 failure, not a blocker to the independent RESEARCH_ONLY lab. The production gate remains unchanged: no second eligible independent provider, no matched price routes, no Stage 2 PASS. The correct response is to keep optional sources disabled until their own eligibility and data-quality checks pass, while continuing unrelated research and C++ contract work.

No personal eligibility attestation was made. No exchange trading account, trading key or order endpoint was used.

## Controlling V21 source requirement

The two-provider requirement is not an accidental implementation preference. The controlling V21.0 master source, section **“2. MULTI-CLASS DATA PROVIDER FEDERATION”**, separates:

- **Class A — Market-Wide Aggregators:** CoinMarketCap, CoinGecko, CoinPaprika and other independently verified free market-wide aggregators. These supply aggregated price, volume, ranking and market metadata.
- **Class B — Public Market-Data Endpoints:** OKX, Binance, Bybit, Kraken, Coinbase, KuCoin, MEXC, Bitget and other venues. The source explicitly requires venue identity to be retained and says venue-specific records must never be silently relabelled as market-wide aggregates.

The same controlling source's L1 acceptance requires at least two independent market-wide reference sources live-tested for overlapping fields and at least one non-exchange market-wide provider tested end-to-end. Its L2 acceptance separately requires integration tests covering at least two independent market-wide providers. The V21.1 Stage 2 numeric acceptance repeats the minimum of two independent live-tested market-wide references.

Therefore KuCoin cannot be counted as the second Class A provider merely because its public exchange endpoints are reachable. The Stage 1 live manifest records KuCoin as `AVAILABLE_PARTIAL` with venue-specific OHLCV/funding and only 6.5 days of hourly OI coverage; it remains Class B and does not satisfy the market-wide reference requirement.

**Decision:** preserve the Stage 2 two-provider gate. Do not weaken it to make the current implementation pass. Keep the RESEARCH_ONLY lab independent and active; the missing second Class A provider blocks only the production federation stage.
