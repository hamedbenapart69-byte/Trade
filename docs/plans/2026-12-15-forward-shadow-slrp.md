# Forward shadow validation of CHART_PATTERN (pre-registration)

Status: PROXY research. Never actionable. Release stays BLOCKED.

Hypothesis (from the 2026-12-13 OOS run, 4h, 9 symbols): confirmed chart patterns (CHART_PATTERN family) have positive net expectancy after costs. Backtest result: n=204, WR 0.578, PF 1.73, DSR_Z 2.49, PBO 0.86 (FAIL). Fragile across Core versions; therefore requires forward (unseen-data) confirmation.

Protocol (fixed now, before any forward data):
- Every 4h Stage 1 Live run aggregates the production 1h L1 candles into UTC-aligned 4h bars and records a signal only if a CONFIRMED chart pattern is confirmed on the newest closed 4h bar. Signals confirmed before the ledger start (start_ms, fixed at first run) or seen late (missed run) are never recorded.
- All 9 (rr in {1,1.5,2}) x (hold in {12,24,48} bars) outcomes are tracked per signal; no configuration is selected on forward data. Stop = pattern invalidation level (structural, never optimised). Entry at the next 4h open; costs 0.04%/side commission + 0.02%/side slippage; funding UNAVAILABLE in L1 (stated, not hidden).
- Evaluation is not done before at least 100 closed forward signals exist per tested configuration. The V21 gates stay fixed (WR>0.50, PF>1.40, DSR_Z>1.00 with trials=9 configs, PBO<0.40 where computable). Failure is reported as failure.
- Source: `cpp/include/cfss/forward_shadow.hpp`; ledger persisted on the `signals` branch at `cpp_runtime/forward_shadow_ledger.v1.json`.

## Addendum 2026-12-25 — scheduling reliability (no protocol change)

Observed on the `signals` branch: from ledger start (2026-12-19 20:00 UTC) to 2026-12-25 03:00 UTC, only 17 of 31 four-hour closes were evaluated, because GitHub delayed or dropped scheduled runs. Under the rule above, patterns on the missed bars are permanently unrecorded, so the forward sample is incomplete for that period. They are not backfilled.

Change: the tracker moved to `.github/workflows/cpp-forward-shadow.yml`, which tries twice an hour and works once per 4h window. Signal definition, configurations, costs, start_ms, the live-faithful rule and the gates are unchanged. This raises the number of attempts; it does not guarantee full coverage.

Known limitation (unchanged by this addendum): entry is simulated at the 4h open although the run that records the signal can occur later in that window. `first_seen_ms` is stored, so this optimistic delay bias must be measured before any evaluation.
