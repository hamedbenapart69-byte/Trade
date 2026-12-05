# Engine V2 — official single walk-forward result (run 47490553086)

Status: **FAILED (both pre-registered engines)** — evidence label: PROXY (frozen Binance Vision data; the
2026-04-01..2026-10-31 holdout is COMPROMISED, so no clean holdout exists).

Source: GitHub Actions run 47490553086, workflow "RESEARCH_ONLY Engine V2 walk-forward (E4-E5, pre-registered, run once)".
Pre-registration: docs/design/engine-v2-preregistration.json (SHA-256 10b908a06487a596d7f66b7ae3bfaa537e1138bb3024f8ef1b975769cf85bf95),
committed before implementation. Gates, robustness, costs and evaluation code are identical to Engine V1 (N trials = 62, lower bound, F-014).
Mechanics tests (synthetic data): ENGINE_V2_TESTS PASS; Engine V1 tests PASS in the same run.

| Family | Trades | WR | PF | PBO | DSR_Z | Stress PF | Positive regimes | Verdict |
|---|---|---|---|---|---|---|---|---|
| E4 flow absorption reversal | 110 | 0.418 | 0.564 | 0.795 | -2.99 | 0.525 | 0/3 | FAIL (also <150 trades) |
| E5 market-wide flow capitulation | 630 | 0.565 | 1.026 | 0.752 | -0.83 | 1.001 | 1/3 | FAIL |

All 10 configs retained; every config has negative span Sharpe. Best: E5:Z2.5_hold6 PF 0.944, E5:Z2.0_hold6 PF 0.961.
E5 WR>0.5 is not an edge: PF≈1.03 after costs with PBO 0.75.

Cumulative: 5 pre-registered engines (E1-E5) tested on this dataset, 0 passed. Total trials now >= 62 (lower bound).
Binding consequences: `signals_enabled=false`, `release_decision=BLOCKED`, `actionable_signal_count=0` unchanged.
E4/E5 are rejected and may not be re-tuned or renamed; any new hypothesis needs a new pre-registration.
