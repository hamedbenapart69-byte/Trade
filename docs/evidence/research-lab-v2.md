# Research Lab v2 — round 2 (pre-registered in `research/lab/lab2.py` docstring before the run)
Same real data, split, costs, gates as v1. 12 new configs; DSR/PBO count all **36** trials. Funding UNAVAILABLE (not modelled).
| Hypothesis | Selected on IS | OOS WR | OOS PF | trades | DSR_Z | PBO | Result |
|---|---|---|---|---|---|---|---|
| H4 daily TS-momentum, long-only, BTC-regime gated | EMA50/20d | 51.5% | 2.34 | 33 | -1.17 | 0.58 | **FAILED** (PBO, DSR) |
| H5 Donchian breakout after vol compression, L/S 4h | N20/3xATR/filter | 30.0% | 1.13 | 207 | -1.44 | 0.37 | **FAILED** (WR, PF, DSR) |
| All 36 pooled | relstrength 14d/3 | 43.7% | 0.84 | 151 | -2.51 | 0.71 | **FAILED** |
Read-out: H4 shows WR/PF above gates OOS but on only 33 trades, IS Sharpe ≈ 0 (selection is noise-level), PBO 0.58 — this is NOT evidence of an edge. OOS window is a bear market (EW buy&hold -46%), so being flat helps any regime-gated long-only rule. No gate relaxed; no LRT/NMT/VTM logic reused. Status: HONEST STOP for H4/H5 as specified.
