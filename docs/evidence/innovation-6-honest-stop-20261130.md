# Innovation Protocol 6 — Honest Stop Assessment

Date: 2026-11-30
Classification: RESEARCH_ONLY / NO_PRODUCTION_PROMOTION

## Evidence considered

- V1 Ichimoku MTF: FAIL — one OOS trade for the event-only breakout candidate; the volume-gated variant produced zero trades.
- V2 stateful Ichimoku MTF: FAIL — 1,858 OOS trades, PF 0.9493, mean net return -0.0427%/trade, MaxDD -21.59%.
- V3 BTC-regime restricted Ichimoku MTF: FAIL — 1,721 OOS trades, PF 0.9666, mean net return -0.0280%/trade, MaxDD -18.73%. Relative PF and drawdown improved, but expectancy remained negative.
- Innovation 5 alternative-market experiment: the registered market-specific performance gate passed on both OKX perpetual and spot: PF 1.2432/1.2678, mean net return +0.3242%/+0.3543% per trade, MaxDD -8.09%/-7.11%, PBO 0.1548/0.1310, and 331/329 OOS trades.
- Innovation 5 family-local DSR: FAIL_95PCT — DSR probability 0.3622 perpetual and 0.3781 spot, below the preregistered 0.95 diagnostic threshold. The six-candidate family is not project-global.
- Brier: `UNAVAILABLE_NOT_CALIBRATED`.
- Funding and market-impact replay: `UNAVAILABLE`; the 0.12% round-trip cost remains a fixed proxy.
- Both Innovation 5 market datasets originate from OKX; this is not independent venue/provider validation.
- Stage 2 provider federation has not passed; CoinPaprika is the only currently production-eligible market-wide provider at this checkpoint.

## Honest Stop decision

1. Stop further parameter tuning, new V4 variants, and additional strategy-family expansion for this Ichimoku line. The three registered versions have been exhausted; R7 prohibits a fourth rewrite cycle.
2. Retain the Innovation 5 4H long-only candidate only as `RESEARCH_ONLY` and preserve its immutable data, registrations, code, PBO and DSR evidence.
3. Do not promote the candidate to production, paper/shadow trading, or active BUY/SELL signal generation. A registered PF/PBO pass does not override the below-threshold DSR, missing funding, proxy costs, or lack of independent provider validation.
4. The project itself is not abandoned. Continue independent engineering work on provider federation, data-quality validation, signal lifecycle, risk controls, delivery and monitoring. Stage progression remains governed by the master source's acceptance gates.
5. Re-open strategy work only after the required data/provider gates are validated and a new, materially different hypothesis is preregistered. No parameter-only restart is permitted.

## MVP decision

- **Production MVP:** NOT APPROVED. No strategy currently meets the full evidence and data-source requirements.
- **Research MVP:** ACCEPTED as an offline, reproducible laboratory only. It may run historical experiments and generate reports, but it must not emit production trading signals.
- **Next engineering focus:** complete the Coinranking diagnostic probe, independently validate its 9-asset coverage and freshness against CoinPaprika, then determine production eligibility without changing any strategy gate.

## SLRP — Innovation 6

- Objective: stop unsupported strategy iteration without abandoning independent project engineering.
- Acceptance: all V1/V2/V3 outcomes and Innovation 5 DSR/PBO evidence recorded; no unvalidated candidate promoted; next executable infrastructure task identified.
- V1: PASS — strategy evidence and failure recorded.
- V2: PASS — stateful lifecycle failure recorded with OOS metrics.
- V3: PASS — regime restriction failure recorded with OOS metrics.
- Innovation 5: PASS as a bounded research experiment; DSR qualification recorded.
- Honest Stop: PASS — no V4, no parameter sweep, no production/shadow promotion.
- Active: no accepted production strategy; research laboratory remains RESEARCH_ONLY.
- Handoff: Stage 2 provider federation live validation; no Stage 3 promotion until Stage 2 acceptance passes.

## Five-question self-critique

1. Future data used? **No** — the research registrations and next-bar execution rules were preserved.
2. Parameters tuned on test? **No** — no thresholds or parameters were relaxed.
3. Costs included? **Partially** — fixed fee/slippage proxy; funding and market impact unavailable.
4. Report in no-signal case? **Yes** — the production signal state remains disabled; the research lab reports failures and limitations.
5. Weakest assumption? **The Innovation 5 candidate's positive backtest statistics are not yet statistically persuasive after DSR deflation and do not include full derivatives carrying costs.**

**Final decision:** Honest Stop is complete for this strategy line, not for the TRADE project. Continue provider and infrastructure engineering; do not manufacture a production strategy pass.

## Superseding infrastructure checkpoint — Stage 2 subsequently passed

After the Honest Stop decision for the Ichimoku strategy line, the independent provider-federation gate was completed without changing strategy gates. Workflow `46427491210` passed with two fresh production-eligible market-wide sources (CoinPaprika and Coinranking), 9/9 asset identity matches and 9/9 multi-source routes. Coinranking's free-tier budget and attribution controls are in place. See `provider-federation-live-gate-20261130.md`.

This later infrastructure PASS does **not** reverse the strategy Honest Stop: the Innovation 5 candidate remains RESEARCH_ONLY because its family-local DSR is below 0.95 and funding/market-impact validation remains unavailable.

**Updated handoff:** Stage 2 is PASS; proceed to Stage 3 (NSS) validation. No production trading signal is enabled by the Stage 2 provider pass.