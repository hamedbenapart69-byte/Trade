# CFSS Roadmap — V21.0+V21.1

**SOLE CONTROLLING AUTHORITY:** MASTER SOURCE V21.0 + V21 EXECUTION PROTOCOL ADDENDUM + V21.1 (Nine-Asset Data Federation Addendum). V19.0 and V18.2 are historical archives only.  
**Status snapshot:** 2026-11-30  
**Production language:** C++  
**Delivery:** Telegram only  
**Execution:** manual only; private exchange accounts, trading keys and automated orders are forbidden.

This roadmap records the V21 reset. V18.2 implementation records remain historical and are not inherited as V21 stage acceptance.

## V21 stage acceptance

| Stage | Scope | Current disposition | Evidence |
|---|---|---|---|
| 0 | Architecture and source authority | **PASS — OWNER ACCEPTED** | Architecture Design V1; Source Register update on V21 branch |
| 1 | Exact-nine C++ L1/L2/L3 vertical slice, safe C10 reporting and Telegram outbound | **PASS — MAIN ACCEPTANCE VERIFIED** | Signals-branch acceptance record: `cpp_runtime/stage1-acceptance-654-attempt-1.json`; main runs 649 and 654, same production source hash, exact 9 assets, Telegram message_ids 123 and 124 |
| 2 | V21.1 provider independence, field-level federation, freshness, fallback equivalence and recovery | **IN PROGRESS — v1 CANDIDATE / NOT ACCEPTED** | Draft PR #196 adds a guarded DefiLlama candidate adapter, schema v1.1.0, parser tests, public-artifact redaction and terms evidence; provider terms, Iran eligibility and constituent independence remain NOT_VERIFIED. See `evidence/stage2-provider-federation-slrp-20261130.md` |
| 3 | Market-regime classification and independent short-squeeze safety | NOT STARTED | Gated by Stage 2 PASS |
| 4 | Independent research hypotheses, pre-registration and falsification | NOT STARTED | Gated by Stage 3 PASS |
| 5 | Walk-forward and OOS validation | NOT STARTED | Gated by Stage 4 |
| 6 | Calibration, costs and net expectancy | NOT STARTED | Gated by Stage 5 |
| 7 | Risk gate and signal lifecycle | NOT STARTED | Gated by Stage 6 |
| 8 | Shadow operation and operational reliability | NOT STARTED | Gated by Stage 7 |
| 9 | Final evidence-based decision | NOT STARTED | Gated by Stage 8 |

A stage may PASS only when its numerical criteria and L1/L2/L3 requirements are independently evidenced. A passing compile or fixture test does not prove live data, Telegram delivery, or trading edge.

## V21 hard constraints

- LRT, NMT and VTM are REJECTED. No cosmetic rename, parameter adjustment, timeframe change, indicator substitution or simple ensemble may recycle them.
- Production code is C++; Python is limited to permitted research and auxiliary validation.
- Public market data only; no exchange-account connection, private trading key, or order execution.
- Telegram is the sole user-facing delivery channel.
- No paid service or paid trial.
- Every stage completes L1 Data, L2 Compute and L3 Delivery.
- REAL / PROXY / UNAVAILABLE / DEGRADED provenance must be explicit.
- V21 statistical gates are fixed: OOS Win Rate >50%, PF >1.40, PBO <0.40, DSR_Z >1.00, with no look-ahead, leakage, survivorship bias or invalid execution assumptions.
- Research cost model: commission 0.04% + conservative slippage 0.02% are each applied per side, giving 0.06% per side and 0.12% round-trip, plus actual funding. This owner-approved convention is mandatory for every subsequent backtest.
- Signal confirmation is executed at the next candle Open in simulation by default, with costs.
- No strategy is actionable while confidence is NOT_CALIBRATED or net EV is unavailable/non-positive.
- Scalp remains disabled or shadow-only until measured end-to-end latency, data freshness and operational reliability pass its dedicated gate.
- Owner-wide autonomous execution authorization is now recorded in `evidence/owner-supreme-execution-authority-20261130.md`; routine per-stage permission is not required. Acceptance gates and safety constraints remain mandatory.

## Stage boundary and acceptance amendment — 2026-11-29

The owner-authorized boundary amendment is recorded in [V21 stage-boundary amendment](evidence/v21-stage-boundary-amendment-20261129.md). Stage 1 acceptance does not require the full V21.1 provider-federation mesh or objective universe-selection freeze. Those requirements remain mandatory in Stage 2. Stage 1 still requires two consecutive complete main-branch runs on the same production source-tree hash, each with exactly nine C10 rows and a persisted Telegram outbound message_id.

## Current V21 blockers

1. **Rejected legacy workflows:** this branch applies job-level `if: false` to all identified LRT/NMT/VTM execution paths and adds a CI regression guard. These controls become effective on the default branch only after this PR is reviewed and merged.
2. **Provider independence (Stage 2):** OKX is the current primary; KuCoin is only partial for OI history (approximately 6.75 days in the latest measured probe); Bybit/Binance were unavailable from the runner and MEXC/Bitget equivalence is unproven. No fallback is assumed until field-level equivalence passes.
3. **V21 Stage 1:** PASS is now evidenced by the accepted two-run record (runs 649 and 654) on one production source-tree hash. The earlier 50-symbol run remains disqualified.
4. **Strategy release:** remains BLOCKED_RESEARCH_NOT_VALIDATED. The recorded candidate has PF 1.136, PBO 0.457 and MaxDD approximately 59.7%; no statistical gate is relaxed.

## Historical V18.2 records

The following references are preserved for audit only and do not imply V21 acceptance:

- V18.2 Stage 1 evidence: evidence/stage1-slrp-report.md
- V18.2 Stage 2 LFS evidence: evidence/stage2-lfs-slrp-report.md
- V18.2 Stage 3 NSS evidence: evidence/stage3-nss-slrp-report.md
- V18.2 Stage 4 liquidity/phase evidence: evidence/stage4-liquidity-phase-slrp-report.md
- V18.2 Stage 5 dual-engine evidence: evidence/stage5-dual-engines-slrp-report.md
- V18.2 Stage 6 calibration evidence: evidence/stage6-meta-cognition-slrp-report.md
- V18.2 Stage 7 risk-gate evidence: evidence/stage7-risk-gate-slrp-report.md

A legacy PR being open or its CI passing does not make it part of the V21 production architecture. No legacy workflow is presumed safe to run merely because it remains in Git history or on main.


## Source archive and workflow governance

- V21.0 is the sole controlling specification. V19.0 is preserved verbatim under `docs/archive/superseded/`; its former constitution path is an archive pointer.
- V18.2 is recorded as superseded with its owner-provided SHA-256 in `docs/archive/superseded/V18.2_ARCHIVE_RECORD.md`. The exact source bytes were not present in the repository at the start of this PR; the archive record does not claim a byte-identical repository copy.
- Rejected LRT/NMT/VTM workflows and their legacy LFS/NSS/liquidity-phase precursor/report jobs are permanently disabled at job level. CI fails if any denylisted workflow is missing a literal job-level `if: false`.
- The controls in this branch are proposals until the owner merges this PR; main remains unchanged by this branch.
