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


## Current-main revalidation and corrective findings — 2026-12-01

### Rebase/port status
- This implementation was ported onto current `main` base `f51e89315abae1e8f98f06340e9cfa31f87add95` on the isolated branch `feat/v21-stage2-provider-federation-main-v1-20261201`.
- Initial current-base C++ build, integrated contract tests, and live reference probe completed successfully in run [46667036710](https://github.com/hamedbenapart69-byte/Trade/actions/runs/46667036710).
- That run is a baseline only. Additional fail-closed routing and artifact-sanitization defects were found during post-run review; the updated revision must pass the workflow again before Stage 2 can be accepted.

### Defects found and corrected before final sign-off
1. **Fallback contract bypass:** the first `route_field` implementation filtered only asset, scope, field and interval. It could select a provider with a different unit, quote currency, history range or methodology. The router now requires a canonical field contract, exact identity matching, and a verified independence assessment against the preferred provider before selecting a fallback.
2. **Outage/independence coupling:** the previous pair-qualification helper required both providers to be live, which made a verified fallback unusable precisely when the preferred provider was down. Independence evidence is now checked separately from current runtime health; the fallback itself must still be live and production-qualified.
3. **Timestamp ordering:** observations whose retrieval timestamp precedes their event timestamp are now rejected.
4. **Public artifact data minimization:** provider prices and volumes were present in the original diagnostic artifact. The probe now strips per-asset raw records and exact left/right prices before artifact persistence; only sanitized metadata, timestamp skew and deviation diagnostics remain.
5. **Provider eligibility correction:** OKX public market-data access is subject to the OKX API Agreement and its geographic eligibility restrictions. The official OKX restricted-location disclosure lists Iran. OKX is therefore marked production-ineligible for this project; the technical reachability of a GitHub runner does not override provider terms. Evidence: [OKX Risk & Compliance Disclosure](https://www.okx.com/help/okx-risk-compliance-disclosure) and [OKX API Agreement](https://www.okx.com/help/okx-api-agreement).
6. **KuCoin:** technical probe evidence is retained, but licence and geographic eligibility remain NOT_VERIFIED; it is not a production fallback.

### New data-provider candidate: CryptoHFTData
- Official pricing documentation describes anonymous access without an account or key, limited to 60 file downloads per minute per IP.
- Files are hourly Parquet archives, published approximately 15 minutes after an hour closes; the published history starts on 2025-06-28. It is not a real-time feed and has no SLA.
- Data families include trades, mark price/funding, open interest, liquidations and order books. It does not provide native OHLCV; candles would need to be derived from trades with strict timestamp normalization and trade-ID gap detection.
- Published terms allow personal/internal use but prohibit redistribution of raw data. The project must not persist raw provider files or expose them in public artifacts. Only derived signals/metrics that cannot reconstruct the raw data may be retained, subject to the provider's terms.
- The reviewed terms page contains no explicit Iran restriction, but this is not provider confirmation or legal clearance. Geography remains NOT_CONFIRMED.
- Known gaps/corrections are substantial and must be encoded as exclusions/quality flags, not ignored. In particular, Binance Futures trade reconnect gaps and mark-price gaps are documented; some historical corrections remain planned.
- Provider registry status: `LIVE_PROBE_PENDING`, `production_eligible=false`. A separate anonymous live probe is running on `research/cryptohftdata-provider-probe-v1-20261201`; this is auxiliary research, not a Python production pipeline.
- Official references: [Pricing](https://www.cryptohftdata.com/pricing), [Terms & Licensing](https://www.cryptohftdata.com/terms), [REST API](https://www.cryptohftdata.com/docs/rest-introduction), [Open Interest Dataset](https://www.cryptohftdata.com/datasets/crypto-open-interest-data), [Trade Dataset](https://www.cryptohftdata.com/datasets/crypto-trades-data), [Known Gaps & Corrections](https://www.cryptohftdata.com/docs/data-gaps-and-corrections).

### Current release disposition
- `production_eligible_provider_count=0`
- `signals_enabled=false`
- `order_execution_enabled=false`
- Stage 2 C++ federation mechanics are **VERIFIED**; the Stage 2 production data gate remains **NOT_ACCEPTED** until at least one provider has verified field coverage, freshness, licence/geographic eligibility, and safe artifact handling.


### Corrected current-base verification — 2026-12-01
- Verified revision: `68144a97ec079081214cca2c66fcf6e90bf8753a`
- Workflow: [46667885824](https://github.com/hamedbenapart69-byte/Trade/actions/runs/46667885824) — `completed / success`
- Build targets: `market_pipeline`, `cfss_unit_tests`, `crypto_universe_tests`, `provider_federation_tests`, `provider_federation_probe` — all built successfully.
- CTest: 3/3 test executables passed; provider federation regression suite reports `cases=21`.
- Live reference probe: CoinPaprika `LIVE_9_OF_9`; Coin Metrics `LIVE_9_OF_9_REFERENCE_PRICE`; CoinMarketCap keyless `UNAVAILABLE_OPTIONAL`.
- Cross-source diagnostic rows: 9. Exact left/right prices are absent from the updated artifact; only deviation, timestamp skew, source age and status remain.
- Artifact: [15497371968](https://github.com/hamedbenapart69-byte/Trade/actions/runs/46667885824/artifacts/15497371968), ZIP SHA-256 `ff45c0ddfc5ca1386a9efbe44cd973038fc22dd9ba6d3abea95e5313bd9065d6`.
- The artifact confirms `production_release_status=BLOCKED_PROVIDER_LICENSE_AND_INDEPENDENCE_NOT_VERIFIED`, `signals_enabled=false`, `order_execution_enabled=false`, and every provider `production_eligible=false`.
- Follow-up cleanup commit `f198cefaf27a9de68766bddc099eb56143a4bc84` removed one unused helper. A subsequent optional-provider parser failure (`json.exception.type_error.306: cannot use value() with array`) was diagnosed as D3 implementation fragility and fixed by isolating each optional provider parser. The corrected run is recorded below.

**Disposition:** C++ federation mechanics and fail-closed tests are verified on the current base. Provider production qualification remains BLOCKED, so Stage 2 is not accepted and no production merge is authorized.


### Optional-provider failure isolation — 2026-12-01
- Failing run: [46668425164](https://github.com/hamedbenapart69-byte/Trade/actions/runs/46668425164), failure: `json.exception.type_error.306: cannot use value() with array` while parsing an optional provider response.
- Diagnosis: D3 — one malformed/changed optional-provider response could abort the entire federation probe, contrary to the rule that optional providers must not block independent sources.
- Correction: per-provider safe parsing now converts parser exceptions into `SCHEMA_INVALID_OPTIONAL` records with empty records; the other provider probes continue independently.
- Corrected revision: `c18d894262799b99f8163c96ef44166589f32dc0`.
- Verification: [46668970133](https://github.com/hamedbenapart69-byte/Trade/actions/runs/46668970133) — completed/success. All five C++ targets built; CTest 3/3 passed; federation suite `cases=21`.
- Live output: CoinPaprika `LIVE_9_OF_9`; Coin Metrics `LIVE_9_OF_9_REFERENCE_PRICE`; CoinMarketCap keyless `UNAVAILABLE_OPTIONAL`. Nine cross-source diagnostic rows. No provider was production-qualified.
- Sanitized artifact: [15501186150](https://github.com/hamedbenapart69-byte/Trade/actions/runs/46668970133/artifacts/15501186150), ZIP SHA-256 `126e7d90d3772cd5a49226b6872802f3454eae8f90d788325d60e6131c74f1d8`.

### CryptoHFTData first live archive probe — 2026-12-01
- Anonymous REST access without an API key was verified from GitHub Actions.
- Run [46666631990](https://github.com/hamedbenapart69-byte/Trade/actions/runs/46666631990), artifact [15500465430](https://github.com/hamedbenapart69-byte/Trade/actions/runs/46666631990/artifacts/15500465430).
- 444 requests: 441/441 Parquet files valid; 0 failed and 0 not found.
- All nine configured symbols were present for `mark_price`, `open_interest`, and `trades`.
- 24-hour file coverage: `mark_price` 24/24 and `open_interest` 24/24 for all nine symbols. `trades` latest-hour files were valid for all nine symbols.
- This verifies endpoint reachability, file presence, and initial Parquet schema only. It does **not** prove event continuity, 30-day OI coverage, two-year history, settled funding history, or production licensing.
- The `funding_rate` field is the current estimated rate repeated in mark-price updates, not a verified settled funding-payment history; it is `PROXY`.
- A follow-up quality probe is checking mark-price event gaps, OI duplicate snapshots, OI timestamp alignment, and trade-ID continuity (24h sample BTC/ETH). Its result is pending.
- Published Terms and Pricing are not fully aligned on downstream products: the Terms prohibit embedding raw data in downstream feeds/services, while Pricing says derived signals/models/software may be owned/sold if raw data cannot be reconstructed. The user's private Telegram-derived-signal use case is therefore `NEEDS_PROVIDER_CONFIRMATION`. No production use or Telegram signal delivery is enabled from this provider pending clarification.
- Provider record is now `LIVE_AUXILIARY_PROBE_24H_ARCHIVE_COVERAGE_VERIFIED`, but `production_eligible=false`.

