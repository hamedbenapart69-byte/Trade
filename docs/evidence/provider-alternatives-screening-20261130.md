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
