# Provider Qualification Audit — 2026-12-07

**Disposition:** `BLOCKED_PROVIDER_LICENSE_GEOGRAPHY_ATTRIBUTION`  
**Qualified providers:** 0  
**Signals enabled:** false  
**Order execution enabled:** false  
**Scope:** private, non-commercial signal system; public data only; no exchange account or trading credentials.

This audit separates four different facts that must not be conflated:

1. Public endpoint reachability from a GitHub Actions runner.
2. Provider license scope and attribution requirements.
3. Geographic / sanctions eligibility for the intended user and runtime.
4. Technical independence of provider methodologies.

A successful HTTP response or an owner risk decision cannot establish items 2 or 3.

## Provider findings

| Provider | License status | Geography status | Production eligible | Current disposition |
|---|---|---|---:|---|
| OKX | NOT_VERIFIED | PROVIDER_BLOCKED | false | Official OKX risk/compliance disclosure lists Iran as a Restricted Location; bypassing restrictions is not an acceptable fallback |
| KuCoin | NOT_VERIFIED | NOT_VERIFIED | false | Current Terms of Use list restricted locations and permit IP-based access restrictions; the available evidence does not confirm Iran eligibility for the intended use |
| CoinPaprika | VERIFIED — personal use only | NOT_VERIFIED | false | Free plan is personal-use only, 20,000 calls/month per IP, 10 requests/second; attribution is required and raw-data redistribution is not permitted on the free tier |
| Coin Metrics Community | VERIFIED — non-commercial CC BY-NC 4.0 | NOT_VERIFIED | false | Community data is free for non-commercial use; attribution is required; geography/runtime eligibility remains unverified |

## Official evidence

### OKX
- Terms of Service: https://www.okx.com/help/terms-of-service
- Risk & Compliance Disclosure: https://www.okx.com/help/risk-compliance-disclosure

The official risk disclosure lists Iran among Restricted Locations and states that OKX may restrict or prohibit platform services there. The registry therefore uses the V21.1 `PROVIDER_BLOCKED` state. Owner acceptance cannot override it.

### KuCoin
- Terms of Use: https://www.kucoin.com/legal/terms-of-use

The current public Terms list Restricted Locations and separately reserve IP-based access restrictions. The reviewed text does not itself confirm that the intended API usage by an Iran-resident owner is eligible. The correct state is therefore `NOT_VERIFIED`, not a guessed `VERIFIED` or `PROVIDER_BLOCKED`.

### CoinPaprika
- API and plan limits: https://coinpaprika.com/api
- Licensing and redistribution: https://coinpaprika.com/api/licensing

The free tier is limited to personal use and requires a “Powered by CoinPaprika” credit. It does not grant raw-data redistribution rights. The license is marked verified only under the project's private, non-commercial use assumption. Geography remains `NOT_VERIFIED`. Required attribution is currently `NOT_IMPLEMENTED` in Telegram delivery, so the source remains blocked.

### Coin Metrics Community
- Official API documentation: https://github.com/coinmetrics/docs-website/blob/master/api.md
- Official Community data license: https://github.com/coinmetrics/data/blob/master/LICENSE

The Community API is free for non-commercial use and the published data archive is licensed under CC BY-NC 4.0. Attribution is required. Whether a personal algorithmic-trading system intended to support profitable trades fits the non-commercial scope is not established by the reviewed terms; license applicability therefore remains `NOT_VERIFIED`. Geography also remains `NOT_VERIFIED`, and required attribution is not yet implemented in Telegram delivery. The Community API rate limit is 10 requests per 6-second sliding window per IP.

Coin Metrics' separate paid-service Master Terms mention sanctioned jurisdictions including Iran. Those paid-service terms are not assumed to be identical to the Community API license; this is another reason not to mark Community API geography as verified without direct confirmation.

## Provider independence

The CoinPaprika/Coin Metrics assessment establishes provider-pipeline/methodology independence only. It does not establish:
- disjoint underlying exchange constituents (`NOT_VERIFIED`);
- statistical independence of prices or returns (`NOT_CLAIMED`);
- provider eligibility for production.

The C++ decision model now reports methodology independence separately from provider-pair qualification. A pair can be methodologically independent while remaining ineligible for production.

## Fail-closed implementation

- `provider_is_qualified` requires `license_status == VERIFIED`, `geography_status == VERIFIED`, a verified free tier, live runtime status, and explicit production eligibility.
- `OWNER_ACCEPTED` is audit metadata only and cannot qualify a provider.
- `record_is_usable` requires independently verified license and geography statuses, plus verified delivery of required attribution.
- The Stage 2 workflow performs local policy/build tests only. It does not call unqualified providers or claim a live Stage 2 PASS.
- The Stage 2 artifact reports `BLOCKED_PROVIDER_LICENSE_GEOGRAPHY_ATTRIBUTION`, zero qualified providers, `signals_enabled=false`, and `order_execution_enabled=false`.

## Requalification requirements

A provider can be promoted only after official evidence establishes the exact intended usage, geographic eligibility, endpoint scope, data rights, required attribution, and runtime feasibility. Any new evidence must be recorded with a source URL, check date, and the exact capability/field scope. No owner acceptance or successful HTTP response can substitute for this evidence.
