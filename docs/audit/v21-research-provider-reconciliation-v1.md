# V21 Research History + Provider Qualification Reconciliation — V1

**As of:** 2026-12-01  
**Branch:** `feat/v21-research-provider-reconciliation-v1-20261201`  
**Base:** `7fa5d071bfa2a31b9dfd468afb55f059ac10b899`  
**Disposition:** PARTIAL RECONCILIATION; PROVIDER GATE BLOCKED  
**Scope:** Historical trial accounting and provider qualification evidence. No strategy execution, signal activation, production routing, deployment, or order execution.

## Executive disposition

The source-level research inventory is now reconciled into one additive, machine-readable V1 snapshot. It does **not** claim that every historical run has been reproduced. It preserves missing outputs as UNAVAILABLE and keeps research families separate where their statistical objects are not comparable.

The current provider evidence does **not** qualify a production data path. HTTP 200 and nine-asset coverage in a single sample are connectivity/coverage observations, not license, geography, contract-scope, freshness-history, or independence qualification.

## 1. Historical trial accounting

### Lab V3: 38, not 36

The source grid confirms 24 V1 configurations + 6 H4 configurations + 8 H5 configurations = **38**. The historical V2 label `ALL36` omitted H5 configuration IDs 36 and 37 from the selection/report loops. The historical report is retained as historical evidence; this reconciliation does not rewrite it.

All historical Lab V3 families failed at least one required gate. Their reported metrics are not accepted as final performance estimates because the independent audit found material execution and validation defects.

### Other research streams

| Stream | Recorded scope | Current evidence status | Statistical treatment |
|---|---:|---|---|
| Legacy VTM | 27 parameter combinations | Rejected; quarantined | Separate family; do not pool with Lab V3 |
| Alpha Discovery PIT 2023 | 12 requested features; 4 threshold proxies | Output metrics not retrieved | Research-only; proxy PBO is not full strategy PBO |
| Simple Volume Rank IC 2023 | 2 symbol-feature pairs | Source present; output missing | Descriptive screen only |
| Multi-factor Rank IC 2023 | 40 symbol-feature pairs | Source present; output missing | Descriptive screen only |
| Multi-factor Rank IC 2024 | 40 symbol-feature pairs | Source/workflow present; output missing | Descriptive screen only |
| Alpha Discovery cross-sectional Rank IC | Up to 12 requested features | Exact output missing | Full-period descriptive statistic, not OOS strategy validation |

A global effective trial count, pooled PBO, or global DSR is **NOT COMPUTABLE** from the retrieved evidence. Adding feature counts, threshold proxies, and strategy configurations would incorrectly treat unlike tests as independent trials.

## 2. Lab V3 validity blockers

The independent audit records these material defects in the historical run:

1. Position state crossed walk-forward test-window boundaries.
2. Funding was not applied strictly at settlement timestamps to positions held before settlement.
3. Four-hour returns were summed rather than compounded for daily aggregation.
4. PBO tie handling used biased ordinal ranks and a non-strict lambda boundary.
5. Two H5 configurations were absent from historical selection/report loops.
6. Historical delisted/perpetual point-in-time membership is incomplete; survivorship remains unresolved.
7. Slippage was not calibrated from order-book or market-impact observations.
8. Original evidence did not retain processed-Parquet hashes and exact gap intervals.

Consequently, historical WR/PF/Sharpe/MDD/PBO/DSR outputs must remain **HISTORICAL / NOT FINAL** until corrected reproduction is executed and its full artifacts are retained.

## 3. Holdout protection

The interval 2026-04-01 through 2026-10-31 is already compromised by prior OOS/design use. It must not be fetched, tuned against, or described as an unseen final holdout. Corrected reproduction is restricted to data ending no later than 2026-03-31 unless the owner approves a separately designed future holdout policy.

## 4. Provider qualification matrix

| Provider | Observed evidence | Blocking condition | Production eligible |
|---|---|---|---|
| OKX | Prior live venue evidence | License and Iran/geography not verified in the retained evidence | No |
| KuCoin | Partial OHLCV/funding/OI probe | OI history only 7 days; 30-day requirement unmet | No |
| CoinPaprika | HTTP 200, 9/9 in sample | Personal-use terms, attribution, and geography require owner/legal review | No |
| Coin Metrics Community | HTTP 200, 9/9 reference-rate sample | CC BY-NC 4.0 owner confirmation; geography and constituent independence unverified; reference rate is not futures execution price | No |
| CoinMarketCap Keyless | HTTP 429, 0/9 | No usable result in the observed run; optional only | No |
| CoinGecko | Not used | Recorded official terms restriction | No |
| CoinLore | Not qualified | Inspected response lacked source timestamp | No |
| Binance Vision | Historical archives reachable from GitHub runner | License and runtime geography not verified; archive is not live venue feed | No |

CoinPaprika/Coin Metrics sample deviation was 0.042%–0.183%, with 55-second timestamp skew across the nine-asset sample. This is a single concordance sample, not a calibrated tolerance or proof of long-run reliability or independent underlying constituents.

**Provider gate result: BLOCKED.** No source is promoted because it responded successfully. Field scope must remain exact: spot/reference-rate data cannot silently substitute for perpetual OHLCV, funding, or open interest.

## 5. Required next work

1. Recover missing Alpha Discovery and Rank IC output artifacts, preserving original run IDs and hashes.
2. Rebuild corrected Lab V3 using only data through 2026-03-31; keep the compromised interval untouched.
3. Persist independent position state per test window, settlement-time funding cashflows, compounded daily returns, and outputs for all 38 configurations.
4. Recompute PBO/DSR only within comparable trial families and only after full decision/search chronology is reconstructed.
5. Run current-branch provider contract, failure-injection, evidence-persistence, and live qualification checks.
6. Keep production routing and signals disabled until every required provider gate passes.

## 6. Acceptance status

- Historical source counts and known research streams: **PARTIALLY RECONCILED**
- Lab V3 corrected statistical reproduction: **NOT YET VERIFIED**
- Missing historical Alpha Discovery/Rank IC outputs: **UNAVAILABLE**
- Global multiple-testing correction: **NOT COMPUTABLE**
- Provider production qualification: **BLOCKED**
- Signals enabled: **NO**
- Orders executed: **NO**

This is a conservative evidence reconciliation, not a claim of production readiness.


## 7. Corrected live probe and parser failure diagnosis — 2026-12-01

The first integrated live run `46644446652` built successfully and passed all three CTest suites, but the live probe aborted with:

`nlohmann::json type_error.306: cannot use value() with array`

The parser assumed nested `quotes` / `quote` fields were JSON objects. The public response contained a non-object nested value. The probe therefore failed before writing evidence, even though provider failures are intended to be isolated.

V1 correction on branch `fix/v21-provider-probe-nested-json-guard-20261201`:
- Added `object_member_or_empty` to the C++ provider-federation contract.
- Nested array, null, and non-object parent values safely resolve to an empty object.
- Added four regression cases; provider federation suite now reports 20 cases.
- No optional provider is made mandatory and no eligibility status is relaxed.

**Corrected live run:** [46658253707](https://github.com/hamedbenapart69-byte/Trade/actions/runs/46658253707)  
**Commit:** `eed8d208006b94cfe62341f9bc852314f4e65457`  
**Artifact:** [15493456625](https://github.com/hamedbenapart69-byte/Trade/actions/runs/46658253707/artifacts/15493456625)  
**Artifact ZIP SHA-256:** `699717fb54568d3f15e3b86c4a2fdbd3de2f8beddf26fd2e76e10038853ed7e3`

Observed:
- C++ build: PASS.
- Three CTest suites: PASS (3/3); provider federation: 20 cases.
- CoinPaprika: `LIVE_9_OF_9`.
- Coin Metrics Community: `LIVE_9_OF_9_REFERENCE_PRICE`.
- CoinMarketCap Keyless: `PARTIAL_DIAGNOSTIC_ONLY`; remains optional.
- Cross-source diagnostic rows: 18.
- Production-qualified providers: **0**.
- Signals: disabled; order execution: disabled.

This closes the parser/implementation defect and proves the live optional-reference probe can complete. It does **not** pass the provider production-qualification gate. License, geography, field-scope and constituent-independence constraints remain unresolved.
