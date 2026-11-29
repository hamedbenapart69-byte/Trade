# V21 Stage Boundary Amendment — 2026-11-29

**Status:** OWNER-AUTHORIZED ENGINEERING AMENDMENT  
**Repository:** `hamedbenapart69-byte/Trade`  
**Purpose:** resolve the Stage 1 / Stage 2 boundary without weakening V21 statistical, risk, security or data-integrity requirements.

## 1. Decision

The exact-nine operational vertical slice is Stage 1. Full provider independence and field-level data federation are Stage 2.

This is a stage-boundary clarification explicitly directed by the owner on 2026-11-29. It does not remove V21.1 requirements; it assigns them to the correct gated stage.

## 2. Stage 1 acceptance

Stage 1 requires two consecutive actual `main` workflow runs with the same production source-tree hash. Each run must independently prove:

- C++20 production build and all registered CTest tests pass.
- Exactly nine owner-pinned assets are read from `config/universe.json`.
- L1 data is collected and validated with source, timestamp, schema and quality provenance.
- C++ L2 emits exactly nine unique C10 states, with no actionable strategy signals.
- Telegram outbound succeeds and a positive `message_id` is persisted.
- Run manifest, L2, universe, release, provider-health, signal, history, performance, coverage and system-status evidence is retained on the `signals` branch.
- Run IDs and scan IDs are distinct across the two runs.
- The actual latest two main-branch workflow executions are the qualifying executions; an older manifest cannot substitute for a failed or missing latest run.
- An immutable aggregate PASS record is written to the `signals` branch.

A run may be `DATA_DEGRADED` and still prove Stage 1's operational reporting path only when all nine C10 rows are present, the degradation is explicit, no row is actionable, and Telegram delivery succeeds. Such a PASS does not mean the market-data environment is healthy or that a strategy is ready.

## 3. Stage 2 acceptance — full V21.1 data federation

The following remain mandatory and cannot be marked PASS during Stage 1:

1. Two independent, live-tested market-wide reference providers with comparable overlapping fields.
2. Canonical provider capability registry and deterministic field-level source routing.
3. Venue-specific adapters for futures OHLCV, funding and OI without cross-domain substitution.
4. Fallback equivalence by canonical asset, market scope, field, unit, interval, time range and methodology.
5. Circuit breaker, bounded retry/backoff, recovery and provider-failure isolation.
6. Numeric freshness, coverage, gap, duplication, schema, timestamp and unit tests.
7. Free-tier quota and official terms/license verification.
8. Nine-asset C10 completeness under provider outages and partial data.
9. Owner-pinned universe provenance audit. The exact nine symbols remain fixed; no substitution or tenth symbol is allowed without explicit owner amendment.

Until Stage 2 passes, `provider_federation_status=INCOMPLETE` and `universe_selection_freeze_status=NOT_VERIFIED` remain valid truthful statuses.

## 4. Telegram boundary

Stage 1 requires outbound Telegram delivery with a persisted positive `message_id`. Inbound `/status` and replay are optional diagnostics, not acceptance criteria. Signal decisions remain in C++ Compute.

## 5. Cost convention

The approved research cost model is:

- Commission: 0.04% per side.
- Slippage: 0.02% per side.
- Total: 0.06% per side; 0.12% round-trip.
- Actual funding is added separately according to the position's holding period and observed funding records.

No strategy backtest may omit costs or substitute estimated funding for missing real records.

## 6. Provider risk note

CoinGecko may be evaluated only as a market-reference candidate after field-scope and cross-source concordance tests. The official Iran-related terms restriction must be disclosed. Owner risk acceptance is recorded, but it does not establish contractual eligibility, and no access control or regional restriction may be bypassed. CoinGecko is never a futures funding/OI fallback.

## 7. Stop conditions

- Stage 2 cannot begin until Stage 1 acceptance is PASS.
- Stage 3 cannot begin until Stage 2 acceptance is PASS.
- Statistical gates remain unchanged: OOS WR >50%, PF >1.40, PBO <0.40, DSR_Z >1.00, with no look-ahead, leakage, survivorship bias or invalid execution assumptions.
- No strategy is released while the existing release gate is BLOCKED.
- No private exchange credentials, trading-account access, paid dependency or order execution is permitted.
