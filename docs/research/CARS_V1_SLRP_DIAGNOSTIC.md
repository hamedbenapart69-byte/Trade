# CARS V1 — SLRP Diagnostic Record

**Research branch:** `research/cars-residual-shock-v1-20261203`  
**Evidence run:** GitHub Actions `47055596288`  
**Evidence commit:** `a452a2536ccc7f5dfd9fe0222034ece4c05033f7`  
**Disposition:** PRELIMINARY FAIL — RETIRE THIS SPECIFICATION; NOT A FORMAL OOS GATE RESULT

## Acceptance status

| Requirement | Result | Evidence |
|---|---|---|
| C++ build | PASS | All C++ targets built in run 47055596288 |
| Regression suite | PASS | 18/18 CTest tests |
| Live input | PASS | 9 assets × 17,532 closed 1h candles |
| OHLCV retrieval errors | PASS | 0 reported across 9 instruments |
| Cost sensitivity | FAIL | All six specifications negative after both cost interpretations |
| Funding cost | UNAVAILABLE | Only 90 funding rows per asset were present in this L1 run; not used in this two-year screen |
| Walk-forward | NOT RUN | Preliminary full-history screen only |
| DSR / PBO | NOT RUN | Not implemented in this preliminary screen |
| Production / actionable | BLOCKED | `actionable=false`, `signals_enabled=false`, `order_execution_enabled=false` |

## V1 result

Cost-B is the conservative interpretation: 0.04% commission plus 0.02% slippage are per-side rates, producing 0.12% round-trip cost per unit gross notional.

| Spec | Trades | Win rate after Cost-B | PF after Cost-B | Mean net return / trade | Implied gross mean / trade |
|---|---:|---:|---:|---:|---:|
| CARS-1 (1h, K=1) | 17,361 | 29.16% | 0.3203 | -12.117 bp | -0.117 bp |
| CARS-2 (1h, K=2) | 17,361 | 22.12% | 0.1978 | -11.860 bp | +0.140 bp |
| CARS-3 (1h, K=3) | 17,361 | 17.12% | 0.1339 | -11.877 bp | +0.123 bp |
| CARS-4 (4h, K=1; primary) | 4,340 | 39.54% | 0.5478 | -12.399 bp | -0.399 bp |
| CARS-5 (4h, K=2) | 4,340 | 34.42% | 0.4358 | -11.736 bp | +0.264 bp |
| CARS-6 (4h, K=3) | 4,340 | 31.11% | 0.3453 | -11.954 bp | +0.046 bp |

Implied gross means are calculated as the logged Cost-B net mean plus the fixed 12 bp Cost-B deduction. They are diagnostics, not independently reported OOS estimates.

## Diagnosis

**Primary code: D2 — Assumption failure.**

Frozen assumption: BTC-orthogonalized cross-sectional residual extremes reverse over 1–4 hours strongly enough to form a tradable beta-neutral pair.

Evidence against the assumption:
- All six pre-registered specifications have OOS-unqualified, full-history preliminary win rates of only 17.12%–39.54% after conservative costs.
- All six profit factors are below 1.0 (0.1339–0.5478), far below the V21 threshold of 1.40.
- The implied gross mean is only -0.399 to +0.264 bp per trade, against 12 bp conservative round-trip costs.
- The primary CARS-4 is the worst on mean net return (-12.399 bp) and still has PF 0.5478.
- Funding was not included. Adding actual funding costs cannot rescue a result already this far below transaction costs.

This is not a formal OOS rejection because the preliminary screen used the full history and did not execute the 6m/2m/1m walk-forward protocol. It is nevertheless sufficient to stop expensive validation of this specification: the gross effect is economically negligible and the cost-adjusted results are consistently poor.

## SLRP record

- **v1:** FAIL — D2, evidence above.
- **v2:** NOT BUILT. Do not tune CARS thresholds, beta window, or hold time to rescue V1.
- **v3:** NOT BUILT.
- **Active:** none.
- **Handoff:** investigate a fundamentally different market mechanism using additional REAL data, not a cosmetic CARS variant.

## Next candidate hypothesis — PBC (data qualification first)

A separate candidate may be investigated: **Perpetual Basis Convergence (PBC)**. It studies the deviation between perpetual mark price and the corresponding spot index, with actual funding settlement as a carry/anchoring variable. This is not a continuation of CARS: its hypothesized driver is the perpetual contract's basis and funding mechanism, not cross-sectional residual returns.

Before any PBC strategy code:
1. Probe historical 1h mark-price and index-price candles for the nine contracts.
2. Extend public funding-rate history from the current 30-day production window and measure actual coverage/settlement intervals.
3. Require point-in-time timestamp alignment, exact instrument mapping, and provider provenance.
4. If the required history is unavailable, label it UNAVAILABLE and stop PBC rather than substitute a proxy.
5. Pre-register PBC independently before any strategy backtest.

No PBC edge is claimed. No production signals are enabled.
