# Forward shadow validation of CHART_PATTERN (pre-registration)

Status: PROXY research. Never actionable. Release stays BLOCKED.

Hypothesis (from the 2026-12-13 OOS run, 4h, 9 symbols): confirmed chart patterns (CHART_PATTERN family) have positive net expectancy after costs. Backtest result: n=204, WR 0.578, PF 1.73, DSR_Z 2.49, PBO 0.86 (FAIL). Fragile across Core versions; therefore requires forward (unseen-data) confirmation.

Protocol (fixed now, before any forward data):
- Every 4h Stage 1 Live run aggregates the production 1h L1 candles into UTC-aligned 4h bars and records a signal only if a CONFIRMED chart pattern is confirmed on the newest closed 4h bar. Signals confirmed before the ledger start (start_ms, fixed at first run) or seen late (missed run) are never recorded.
- All 9 (rr in {1,1.5,2}) x (hold in {12,24,48} bars) outcomes are tracked per signal; no configuration is selected on forward data. Stop = pattern invalidation level (structural, never optimised). Entry at the next 4h open; costs 0.04%/side commission + 0.02%/side slippage; funding UNAVAILABLE in L1 (stated, not hidden).
- Evaluation is not done before at least 100 closed forward signals exist per tested configuration. The V21 gates stay fixed (WR>0.50, PF>1.40, DSR_Z>1.00 with trials=9 configs, PBO<0.40 where computable). Failure is reported as failure.
- Source: `cpp/include/cfss/forward_shadow.hpp`; ledger persisted on the `signals` branch at `cpp_runtime/forward_shadow_ledger.v1.json`.
