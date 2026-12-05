# Engine V1 — official single walk-forward result (run 47414757491)

Status: **FAILED (all three pre-registered engines)** — evidence label: PROXY (public-data walk-forward on
stitched OOS; the 2026-04-01..2026-10-31 holdout is COMPROMISED, so no clean holdout exists).

Source: GitHub Actions run 47414757491, workflow "RESEARCH_ONLY Engine V1 walk-forward (E1-E3, pre-registered, run once)",
commit 74e7067. Configs, grids and gates were fixed in docs/design/engine-v1-preregistration.json (SHA in the MD) before the run.
No threshold was changed; no config was removed or re-tuned after the run.

| Family | Trades | WR | PF | PBO | DSR_Z | Stress PF | Regime breadth | Verdict |
|---|---|---|---|---|---|---|---|---|
| E1 funding-crowding unwind | 1025 | 0.510 | 0.930 | 0.407 | -1.99 | 0.874 | fail | FAIL |
| E2 vol compression/expansion | 361 | 0.377 | 0.884 | 0.137 | -2.30 | 0.860 | fail | FAIL |
| E3 BTC lead-lag laggard catch-up | 197 | 0.543 | 1.164 | 0.791 | -0.95 | 1.126 | pass | FAIL |

Gates (unchanged): WR>0.5, PF>1.40, PBO<0.40 (CSCV S=16), DSR_Z>1.0, plus robustness (slippage-stress PF>1.2, >=2 positive regimes).

Per-config: 14 configs; best single config E1:Z2.5_hold6 PF 1.05 (span Sharpe 0.06) — not distinguishable from zero after costs.
Notes: E3 shows the only positive PF but PBO 0.79 indicates in-sample selection is unreliable; it is not evidence of an edge.

Consequences (binding): `signals_enabled=false`, `release_decision=BLOCKED`, `actionable_signal_count=0` remain. No engine is promoted.
Rejected-strategy re-entry rule applies: E1-E3 may not be re-run with tuned parameters or renamed variants; a new hypothesis
requires a new pre-registration.
