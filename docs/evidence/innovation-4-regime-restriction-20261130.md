# Innovation Protocol 4 — BTC Regime Restriction (V3)

Workflow run: `46422564564`
Artifact: `15380415136` (`research-only-okx-nine-asset-v3`)
Downloaded artifact ZIP SHA-256: `492394108b052ba19d50305aa5514acda3bb339264e56989f8ff20a85d0d0bfe`
Registration: `ichimoku-mtf-v3-btc-regime`
Registration SHA-256: `f3bfc66201edf4c6b96ff772883cefd875409046b7315bbc19c092cdc3f7c421`
Generated: `2026-11-30T12:55:54Z`
Classification: `RESEARCH_ONLY`
Dataset quality: PASS; exact V1 reference comparison: PASS_EXACT_REFERENCE
Stage 2 promotion: `NOT_ELIGIBLE_STAGE2_UNCHANGED`

## Hypothesis and falsification

V3 restricted persistent asset Ichimoku positions to the direction of the contemporaneously closed BTC 1H EMA50/EMA200 regime. No indicator or risk parameters were changed. The preregistered falsification conditions were V3 PF <= V2 PF, V3 mean net return <= 0, or fewer than 100 OOS trades.

## OOS results

| Strategy | Trades | Win rate | PF | Mean net return/trade | MaxDD | Sharpe |
|---|---:|---:|---:|---:|---:|---:|
| V3 BTC-regime restricted | 1,721 | 39.22% | 0.9666 | -0.0280% | -18.73% | -0.2608 |
| V2 stateful reference | 1,858 | 39.40% | 0.9493 | -0.0427% | -21.59% | -0.4131 |

Costs: 0.12% round trip (0.04% fee + 0.02% slippage per side). Funding remains unavailable and excluded. Sharpe uses the complete hourly OOS grid.

## Gate diagnosis

- Minimum OOS trades >=100: PASS (1,721).
- V3 PF > V2 PF: PASS (0.9666 > 0.9493).
- V3 PF >=1.20: FAIL (0.9666).
- Positive mean net return: FAIL (-0.0280% per trade).
- MaxDD <=25%: PASS (-18.73%).
- PBO <0.50: UNAVAILABLE_NOT_COMPUTED; not treated as a pass.
- Comparative gate: FAIL_CORE because mean net return is negative.
- V3 PF improved by 0.0173 and MaxDD improved by 2.85 percentage points versus V2, but neither change creates positive expectancy.

## Timestamp and implementation controls

- BTC regime definition: BULL when closed BTC EMA50 > EMA200; BEAR when closed BTC EMA50 < EMA200; otherwise TRANSITION.
- Long permission requires bullish asset Ichimoku MTF state and BULL BTC regime; short permission requires bearish asset state and BEAR regime; TRANSITION permits no position.
- BTC EMA state is forward-filled only from the actual closed hourly candle timestamp.
- The complete RESEARCH_ONLY deterministic test suite passed before the run.
- The exact 9-asset dataset and market-data content hash matched the V1 reference. No parameter tuning or threshold relaxation occurred.

## SLRP — V3

- Acceptance: at least 100 OOS trades; PF >=1.20; positive mean net return; MaxDD <=25%; PBO <0.50; comparative PF above V2.
- V1: FAIL — event-only MTF breakout confirmation produced only one OOS Ichimoku trade; volume-gated variant produced zero. The repeated one-bar baseline was not a valid persistent-position lifecycle.
- V2: FAIL — corrected stateful Ichimoku MTF produced 1,858 OOS trades, PF 0.9493, mean net return -0.0427%/trade and MaxDD -21.59%; PF below 1.20 and negative expectancy.
- V3: FAIL — 1,721 trades and lower drawdown, but PF 0.9666 remains below 1.20 and mean net return remains negative. PBO is unavailable and cannot be assumed to pass.
- Diagnosis: D2_ASSUMPTION — BTC regime alignment improved relative PF and drawdown but did not establish a positive edge; D5_REGIME — performance remains weak across the observed OOS regime sample; D4_THRESHOLD — fixed PF and expectancy criteria remain unmet. No threshold was relaxed.
- Active: no accepted production strategy; the V3 implementation remains RESEARCH_ONLY.
- Handoff: Innovation Protocol 6 — Honest Stop assessment. No V4, no parameter sweep, no production promotion.

## Five-question self-critique

1. Future data used? **No** — BTC regime uses closed hourly bars; next-bar-open entries.
2. Parameters tuned on test? **No** — no parameter changes; regime assumption was preregistered.
3. Costs included? **Partially** — fixed 0.12% proxy; funding and market impact are not included.
4. No-signal case? **Yes** — no production signal is emitted; research-only status is preserved.
5. Weakest assumption? **The BTC EMA regime is a coarse proxy for market state and did not produce positive OOS expectancy.**

**Decision:** Innovation Protocol 4 is complete and failed its performance hypothesis. The lower drawdown is descriptive improvement, not an edge or a pass. Innovation Protocol 5 has a separate registered research PASS with CSCV PBO for the six-candidate 4H long-only family, but it remains same-provider OKX spot/perpetual research and does not satisfy Stage 2 provider federation.
