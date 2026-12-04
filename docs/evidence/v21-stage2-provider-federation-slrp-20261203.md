# V21.1 — STAGE 2: PROVIDER FEDERATION SLRP

**As of:** 2026-12-03  
**Status:** IN_PROGRESS — v2 active; no Stage 2 PASS declared  
**Branch:** `feat/stage2-field-router-20261202`  
**Primary PR:** #202  
**Production signals:** disabled  
**Order execution:** absent

## Objective

Build a provider federation that supplies real, timestamped, correctly scoped market-wide reference prices and venue-specific derivatives data for the exact nine-asset candidate universe. Preserve provenance, reject false equivalence, and fail closed when provider qualification, field coverage, freshness, or source comparison is incomplete.

## Acceptance criteria

1. At least two qualified, non-exchange market-wide provider pipelines return valid observations for all 9 canonical assets.
2. Comparisons contain exactly 9 unique canonical assets, explicit USD/USD quote matching, timestamp skew <= 300,000 ms, and finite deviation <= 2.0% as a gross-error sanity bound only (not a calibrated threshold).
3. Independence semantics are explicit: vendor-pipeline/methodology independence may be verified; underlying constituent-market overlap is reported separately; statistical independence of prices/returns is never claimed without evidence.
4. Derivatives records retain exact venue, contract, instrument and settlement scope. No cross-venue field splicing.
5. Required research history and live freshness are verified for all 9 assets; incomplete secondary history remains PARTIAL and is never presented as equivalent.
6. C++ regression tests, live provider probes, schema validation, provenance and fail-closed behavior pass on the same commit.
7. L1 and L2 evidence are not sufficient by themselves; L3 delivery must be revalidated on the production branch.
8. No raw provider market data is published or redistributed; no exchange trading credentials, order placement, or automated execution.

## Versions and diagnosis

### v1 — FAIL

- **D3 — Implementation:** the provider probe used a hard-coded local registry rather than the committed provider registry, so it did not validate owner decisions or actual production qualification.
- **D3 — Field equivalence:** cross-venue derivatives fallback could treat a KuCoin funding series as equivalent to an OKX funding field based only on canonical asset/field/interval. This violates exact venue/instrument scope.
- **D1 — Reference-source evidence:** an earlier reference-federation PASS used CoinPaprika plus the OKX exchange index. An exchange index is not a second non-exchange market-wide reference provider and cannot satisfy the reference-pair gate.
- **Evidence:** earlier Stage 2 runs and direct source inspection. These results are not accepted as Stage 2 PASS.

### v2 — ACTIVE; verification pending

Implemented corrections:

- Reference federation uses CoinPaprika + Coin Metrics, not CoinPaprika + the OKX index.
- The live probe loads `config/provider-registry.v1.json` rather than a hard-coded local registry.
- The registry records separate vendor acquisition/calculation pipelines while explicitly preserving:
  - `underlying_constituent_overlap_status = NOT_VERIFIED`
  - `statistical_independence_status = NOT_CLAIMED`
- Reference comparison requires 9 unique canonical assets, USD/USD, bounded timestamp skew, finite deviations, and the existing gross-error sanity bound.
- Derivatives routing requires exact `source_instrument_scope`; cross-venue funding/OI substitution is rejected.
- Regression tests cover unverified pairs, quote mismatch, timestamp skew, duplicate/missing assets, exchange-index substitution, and cross-venue derivative rejection.

**Prior exact-revision evidence (not proof for later commits):**

- C++ provider-federation tests: 37 cases PASS on an earlier v2 revision.
- C++ Foundation: 17/17 tests PASS on an earlier v2 revision.
- CoinPaprika and Coin Metrics each returned 9/9 live reference-price records in the provider probe.
- Earlier OKX live collection observed, per asset, 17,532 hourly candles, 90 funding rows, 720 OI rows and zero collection errors. A later PR L1/L2 replay used the shared real-data cache; it is not described as a fresh exchange fetch.
- KuCoin two-year hourly OHLCV remains PARTIAL (0/9 assets met the full two-year coverage criterion); it is not an equivalent two-year fallback.
- PR-run Telegram delivery is skipped by workflow design; current-revision L3 acceptance is pending.

### v3 — NOT BUILT

No v3 is authorized yet. Per R11, it may be built only after v2 produces a real FAIL with a specific D-code and evidence.

## Current blockers

1. The latest canonical-registry probe integration requires a fresh exact-commit C++ build, regression run and live provider probe.
2. Production-branch Telegram/L3 validation is pending.
3. `config/universe.json` remains `CANDIDATE_SEED_ONLY`; the nine assets are not yet a statistically verified liquidity-selected universe.
4. CoinRanking is the preferred free candidate for 30-day volume history and exchange-coverage comparison. It requires a free API key; its free plan, endpoint entitlements, terms, geography and runtime must be verified before production qualification.

## Escalation and budget

- Maximum versions: 3.
- v1: consumed (FAIL).
- v2: active.
- v3: reserved for a real v2 failure only.
- If v3 fails, execute the V21.1 Innovation Protocol; do not relax acceptance thresholds.

## Handoff

Do not start Stage 3 until the corrected provider probe and live market pipeline pass on one exact commit, L3 delivery is revalidated, and the owner-approved nine-asset liquidity-selection process is defined. Signals remain disabled until strategy validation and risk gates pass.
