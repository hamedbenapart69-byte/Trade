# Research Trial Registry — V21 Audit

**As of:** 2026-12-01  
**Status:** Source-level reconciliation completed; historical output gaps remain.  
**Scope:** Research accounting only. This document does not promote, reactivate, or enable any strategy.

## 1. Current Lab V3 trial accounting

| Research batch | Registered configurations | Historical reporting issue |
|---|---:|---|
| Lab V1 | 24 | Historical source/report retained |
| H4 | 6 | 3 EMA choices × 2 lookbacks |
| H5 | 8 | 2 Donchian lengths × 2 ATR stops × 2 compression settings |
| **Corrected total** | **38** | Historical V2 report said ALL36 and omitted H5 IDs 36 and 37 |

The corrected source grid is 24 + 6 + 8 = 38. The historical ALL36 report is preserved as written and marked erroneous; it is not silently rewritten.

## 2. Earlier VTM research — rejected and quarantined

The pinned VTM result artifact (run `45125243169`, artifact `14795915555`) contains 27 parameter combinations and 347 trades over the scored OOS period 2023-07-01 through 2023-12-31.

| Metric | Retrieved result |
|---|---:|
| Win rate | 36.02% |
| Profit factor | 0.998 |
| Maximum drawdown | -10.46% |
| Net return | -0.145% |
| Sharpe | 0.094 |
| PBO | 0.65 |
| DSR Z | -31.01 |
| Trades | 347 |

All four recorded VTM gates failed. Funding was unavailable and omitted. The PIT universe artifact is checksum-backed but uses a proxy for historical perpetual status rather than a complete historical exchangeInfo status series. VTM remains quarantined and is not eligible for V21 production promotion.

## 3. Alpha Discovery and Rank IC — separate research streams

The source history shows additional experiments beyond the 38 Lab V3 configurations:

- **Alpha Discovery PIT 2023:** 12 requested feature hypotheses, six-month training/two-month testing, one-month step, three-day purge. Its PBO is explicitly a four-threshold proxy, not a full strategy-selection PBO. It uses close-to-close three-day predictive returns, not V21 next-bar execution. The report artifact and exact numeric metrics were not recovered in this audit.
- **Simple Volume Rank IC 2023:** BTC and ETH spot; two symbol-feature pairs; three-day forward return. The source exists, but the numeric execution output was not recovered.
- **Multi-factor Rank IC 2023 and 2024:** ten spot symbols × four features = 40 symbol-feature pairs per year. The source calculates per-symbol Spearman Rank IC and Newey-West HAC t-statistics. Exact result outputs were not recovered.
- **Alpha Discovery cross-sectional Rank IC:** up to 12 features; mean daily cross-sectional Spearman Rank IC on PIT-member observations, requiring at least 10 symbols per date and 30 qualifying dates. The code explicitly describes the full-2023 result as descriptive, not OOS-only, and not used to select the fitted model features. Exact numeric outputs were not recovered.

These are not interchangeable trial types. A factor-screening correlation, a threshold proxy, a LightGBM close-to-close prediction and a 4h executable strategy configuration must not be treated as independent trials in one pooled PBO matrix.

## 4. Global multiple-testing decision

A single global effective trial count, global DSR correction or pooled PBO is **UNAVAILABLE** from the currently retrieved evidence. Producing one by simply adding 38 + 27 + feature counts would be statistically invalid.

Before a global correction can be calculated, the project must recover the missing historical output artifacts, reconstruct the chronology of research decisions, identify which experiments influenced later hypotheses, and estimate dependence only among comparable trial streams.

## 5. V21 disposition

- VTM: **QUARANTINED**
- Alpha Discovery: **RESEARCH_ONLY**
- Rank IC: **DESCRIPTIVE_SCREENING_ONLY**
- Lab V3: **38 configurations registered; historical strategy failures retained**
- Production signals enabled by this registry: **No**
- Exchange orders executed: **No**

**F-014 disposition:** Partially resolved. Known research streams and candidate counts are now registered separately. Recovering missing Alpha Discovery/Rank IC result artifacts remains necessary before any defensible global multiple-testing correction.
