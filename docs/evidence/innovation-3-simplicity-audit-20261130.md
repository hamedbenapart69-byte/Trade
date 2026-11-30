# Innovation Protocol 3 — Simplicity Audit

Source: V2 OOS artifact 15359945851 / run 46381825323
Dataset: exact locked nine-asset OKX 1H OHLCV, 17,520 bars per instrument
Classification: RESEARCH_ONLY
No new strategy version, no parameter tuning, no thresholds changed.

## Existing simple baselines — OOS

| Baseline | OOS trades | Win rate | PF | Mean net return/trade | MaxDD |
|---|---:|---:|---:|---:|---:|
| EMA 50/200 | 1,425 | 37.96% | 0.7757 | -0.2180% | -31.57% |
| Donchian 20 | 4,501 | 39.55% | 0.8643 | -0.1250% | -52.98% |
| Cross-sectional relative strength | 5,502 | 38.59% | 0.7655 | -0.1401% | -57.75% |
| True Buy & Hold test-window lifecycle | 153 | 39.87% | 0.7776 | -3.0163% | -71.03% |

All baselines include the same fixed 0.12% round-trip fee+slippage proxy. Funding is not included. PBO/DSR/Brier remain UNAVAILABLE. No baseline reaches PF 1.0, and all have negative mean net return.

RSI baseline: NOT PRESENT in the verified V2 artifact; it is not inferred or fabricated.

## Decision

- Simplicity audit: COMPLETE.
- Simplest candidate with positive OOS edge: NONE.
- Gate status: FAIL.
- Diagnosis: D2_ASSUMPTION — the tested simple trend/breakout/relative-strength assumptions do not cover transaction costs in this sample. Donchian 20 is the least poor by PF but remains materially below 1.0 and has 52.98% MaxDD.
- No V4 or parameter sweep is authorized.
- Handoff: Innovation Protocol 4 is already represented by V3 BTC regime restriction and failed. Proceed to Alternative Market only with independent, timestamped, eligible data; otherwise Honest Stop.
