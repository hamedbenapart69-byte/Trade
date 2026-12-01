# V21.1 Stage 2 — Provider Federation V1 (Implementation Record)

**Status:** PORTED TO CURRENT MAIN BASE — INTEGRATED BUILD/TEST REVALIDATION PENDING; PRODUCTION QUALIFICATION BLOCKED  
**Branch:** `feat/v21-stage2-provider-federation-main-v1-20261201`  
**Base:** `main` at `f51e89315abae1e8f98f06340e9cfa31f87add95`  
**Scope:** canonical field contract, fallback compatibility, qualification gate, optional provider probes.

## 1. Why this V1 exists

Stage 1 was accepted by two consecutive main-branch runs and an immutable acceptance record on the `signals` branch. Those runs were explicitly `DATA_DEGRADED`; Stage 1 acceptance proves the nine-row reporting and Telegram delivery path, not healthy provider federation.

The latest retained L2 evidence identifies `MARKET_REFERENCE_FEDERATION_INCOMPLETE` for all nine assets. OKX is the current primary venue; KuCoin's live probe had real OHLCV/funding but only 7-day hourly OI coverage, below the 30-day requirement. Bybit returned HTTP 403 and Binance Futures returned HTTP 451 from the GitHub runner. MEXC and Bitget endpoint reachability did not establish adapter equivalence.

## 2. Implemented in V1

- Added `cfss/provider_federation.hpp` with canonical provider-record validation, provider qualification, field-level routing and strict fallback-equivalence checks.
- Fallback requires exact canonical asset, market scope, field, unit, quote currency, interval, methodology and historical range; provider IDs must differ; timestamps must be within the configured skew.
- Spot aggregate, exchange index and perpetual contract data are not interchangeable.
- PROXY, stale, future-dated, unlicensed, geography-unverified or unqualified records cannot enter production routing.
- Added deterministic C++ tests for scope mismatch, unit mismatch, interval mismatch, methodology mismatch, stale/future timestamps, proxy rejection, provider outage, optional provider isolation and no-qualified-provider behavior.
- Added `config/provider-registry.v1.json` with explicit provider classes, access limits, status, license/geography uncertainty and optionality.
- Added a C++ live probe for CoinPaprika Free, CoinMarketCap Keyless and Coin Metrics Community Reference Rates. It stores normalized nine-asset records and response hashes, not the raw bulk payload.\n- Integrated Coin Metrics 1m reference-price diagnostics into the production L1 market-reference artifact on this feature branch; the L1 admission gate remains closed until provider qualification passes.\n- Fixed Stage 1 persistence so `market_reference.v1.json` is copied to the `signals` branch and its stored SHA-256 is checked against the run manifest.
- CoinMarketCap Keyless is optional and diagnostic-only. It is not a mandatory dependency and is not promoted to production.\n- Coin Metrics Community is a provider-distinct reference-rate candidate: no API key for Community endpoints, a 1m ReferenceRateUSD series, and published CC BY-NC 4.0 non-commercial terms. It remains owner-confirmation-required; underlying constituent-market overlap has not been audited, so statistical/provider independence is NOT_VERIFIED. No legal or account-eligibility attestation is made.
- CoinPaprika is marked personal-use-only; license/attribution/geography remain owner-review or NOT_VERIFIED. No legal or account-eligibility attestation is made.
- CoinGecko remains excluded from runtime probes due the documented Iran-related terms restriction. No restriction is bypassed.
- Added a branch-only GitHub Actions workflow; it does not send Telegram messages, write to the production `signals` branch, enable signals, or execute orders.

## 3. Live probe evidence\n\n**GitHub Actions run:** `46634545176`  \n**Commit:** `fe2aa8dd39dad00fd3b7d7d8c46f47d8bc875d03`  \n**Artifact:** `15481137562` (`stage2-provider-federation-v1-46634545176`)  \n**Artifact ZIP SHA-256:** `6432e04729b060b3d52e5503ac518617ee0d070cdafe417b0adf19c01f0efebd`\n\n| Provider | HTTP | Valid assets | Observed result | Production eligibility |\n|---|---:|---:|---|---|\n| CoinPaprika | 200 | 9/9 | All nine source timestamps were within the published 10-minute refresh interval | false — personal-use terms/attribution and geography remain unverified |\n| Coin Metrics Community | 200 | 9/9 | 1m ReferenceRateUSD for all nine assets; all observed ages were within the local 3-minute freshness threshold | false — CC BY-NC 4.0 owner confirmation and geography remain unverified |\n| CoinMarketCap Keyless | 429 | 0/9 | Optional candidate rate-limited; no effect on the other two providers | false — not a mandatory dependency |\n\nThe observed CoinPaprika/Coin Metrics price deviations ranged from approximately **0.042% to 0.183%** across the nine assets; timestamp skew was 55 seconds in this sample. This is one live concordance sample, not a calibrated tolerance, not proof of long-run reliability, and not proof that their underlying constituent markets are independent. The artifact records `independence_status=NOT_VERIFIED`.\n\nThe live probe completed 13 provider-contract cases on this earlier revision. The expanded suite now adds explicit independence-gate tests; the current integrated build is pending.\n\n## 4. Stage 2 V1 acceptance mapping

| Criterion | V1 implementation | Current status |
|---|---|---|
| Canonical provider contract | Typed JSON contract and strict validation | Implemented; tests pending |
| Field-level routing | Registry priority plus quality/license/geography gates | Implemented; tests pending |
| Exact fallback equivalence | Asset/scope/field/unit/interval/methodology/time checks | Implemented; tests pending |
| Optional provider isolation | CMC Keyless probe cannot block production path | Implemented; live probe pending |
| Provider terms/quota evidence | Capability registry with explicit unknowns | Partial; external terms remain unverified |
| Two independent qualified reference providers | CoinPaprika + Coin Metrics Community candidates | NOT_VERIFIED; Coin Metrics non-commercial license requires owner confirmation and live 9-asset coverage probe |
| Nine-asset live coverage | Probe expects exactly nine manifest assets | Live probe pending |
| L1/L2/L3 production acceptance | Not changed on main | NOT_ACCEPTED |

## 5. External source facts to retain

- CoinPaprika Free: no key/account, 20,000 calls/month per IP, personal use only, one-year daily history, latest full-day OHLCV, updates up to 10 minutes; attribution is required. This does not prove Iran eligibility or owner-specific terms compatibility.
- CoinMarketCap Keyless: official public endpoint subset requires no signup/key; official docs position it for prototypes, response-shape evaluation and one-off queries. It is not assumed to be a recurring production entitlement.\n- Coin Metrics Community: official docs describe no-key Community API access, a general 10-requests-per-6-seconds IP limit, CC BY-NC 4.0 non-commercial use, and ReferenceRateUSD frequencies including 1m. Official Community documentation differs on granular history depth (one page describes seven data points; the Reference Rates page describes up to 24 hours for 1m/1h/1s). The probe requests only the latest 1m point and makes no historical-depth claim. Coverage of all nine configured assets was live-tested from the GitHub runner; Iranian direct access is not required by this cloud-run pipeline and is not claimed.
- CoinGecko: excluded from this runtime due the official excluded-country terms restriction recorded in the V21.1 source.
- CoinLore: not qualified for freshness-sensitive routing because the inspected ticker response did not expose a source timestamp.

Official provider documentation reviewed:
- Coin Metrics Community API and non-commercial license: https://github.com/coinmetrics/docs-website/blob/master/api.md
- Coin Metrics Community Data offering and no-key access: https://github.com/coinmetrics/product-docs/blob/master/docs/packages/coin-metrics-community-data.md
- Coin Metrics ReferenceRateUSD methodology, frequencies and community history limits: https://github.com/coinmetrics/product-docs/blob/master/docs/market-data/reference-rates-overview/reference_rate.md
- CoinMarketCap Keyless public API guidance: https://coinmarketcap.com/api/documentation/v1/

## 6. Safety invariants

- `signals_enabled=false`.
- `order_execution_enabled=false`.
- No exchange trading credentials.
- No provider is production-qualified merely because an HTTP request returned 200.
- If no provider meets all capability, field-scope, freshness, free-tier, license and geography requirements, the router returns no source and dependent analysis remains degraded/unavailable.

## 7. Next technical work

1. Run the branch C++ tests and live provider probes; preserve exact workflow artifact and hashes.
2. Add field-specific OHLCV/funding/OI adapter contract tests and outage/failure injection for 429, 5xx, malformed payload, pagination failure and stale data.
3. Fix Stage 1 evidence retention: the run manifest currently marks `market_reference` retained on `signals`, but the actual `signals` tree does not contain the corresponding per-run market-reference artifact. This must be corrected before claiming Stage 2 evidence persistence.
4. Complete second independent non-exchange provider qualification only if a genuinely free, recurring, terms-compatible and regionally usable path is demonstrated. Otherwise keep the field/source unavailable and Stage 2 blocked.
5. Integrate L1/L2/L3 changes only after branch validation and the required production-change approval.

**No Stage 2 PASS is claimed by this record.**
