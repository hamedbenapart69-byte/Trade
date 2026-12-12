# CFSS V21 Analytical Core Architecture — v1

**Status:** Research implementation in progress; not production-authorized  
**Parent authority:** V21.0 Master Source and V21.1 Data & Universe Addendum  
**Scope:** Causal market analysis, evidence construction, and the boundary between analysis and strategy  
**Production language:** C++20  
**Delivery boundary:** Telegram only; manual execution only

This document is subordinate to the V21.0/V21.1 source documents. It does not change their gates, asset count, risk controls, provider rules, or manual-trading boundary.

## 1. Architectural objective

Build a deterministic, causal analytical layer that converts immutable, provenance-bearing market observations into descriptive market evidence. The analytical layer must improve the quality of later strategy research without becoming a hidden strategy or emitting trade instructions.

The analytical core is not a signal engine. It must not authorize, size, route, or execute a trade.

## 2. End-to-end boundary

PUBLIC PROVIDERS
→ CANONICAL DATA / PROVENANCE
→ DATA QUALITY AND FIELD ROUTING
→ CAUSAL FEATURE EXTRACTION
→ ANALYTICAL OBSERVATIONS
→ CORRELATION-AWARE EVIDENCE FUSION
→ INDEPENDENT STRATEGY ENGINES
→ RISK / RELEASE GATES
→ C10 NINE-ASSET REPORT
→ TELEGRAM DELIVERY

The analytical core currently consumes normalized OHLCV bars produced upstream; provider adapters and routing remain outside this module. The current Bar type does not carry full provider/market-scope provenance, so the upstream integration must bind the source manifest and exact instrument scope to the analytical run before this can be treated as a complete canonical-data contract.

## 3. Analytical modules

### 3.1 Market structure

- Confirmed pivots require the configured right-side confirmation bars.
- Swing labels: HH, HL, LH, LL, EQH, EQL.
- BOS and CHoCH are event-based; each structural level is consumed at most once.
- Structure is causal and prefix-stable. A future bar must not revise an already confirmed historical observation.
- Equal highs/lows are not forced into directional HH/HL/LH/LL labels.

### 3.2 Candlestick context

Candlestick geometry is descriptive. A candle pattern does not become bullish or bearish merely because its name implies a direction. Directional interpretation requires a valid, causal market context. Multiple patterns on the same candle share one price-event evidence group.

The current core includes a limited set of context-aware candle patterns. The broader classical catalogue remains an extension task; it must be added only with explicit geometry, confirmation, invalidation, and regression tests.

### 3.3 Price action

The v0.2 observation layer currently detects:

- Sweep and reclaim of a confirmed swing high/low.
- Confirmed close breakout.
- Retest hold.
- Failed breakout.
- Two-close acceptance beyond a level.
- Impulse bars using a range/body rule normalized by ATR.

These are OHLCV-derived observations, not order-flow facts. They must be labelled accordingly. A price-derived sweep is not proof of actual resting liquidity or stop execution.

### 3.4 Chart geometry

The v0.2 observation layer currently detects:

- Double top / double bottom.
- Head-and-shoulders / inverse head-and-shoulders.
- Symmetrical, ascending, and descending triangles.
- Rising and falling wedges.

A pattern is directional only after its required confirmation event. Forming patterns remain non-directional and are excluded from fused directional evidence.

Flags and pennants are not implemented yet. They require an objectively specified impulse leg, consolidation geometry, confirmation rule, and invalidation rule before implementation.

### 3.5 Regime and multi-timeframe context

The v0.1 core currently emits a descriptive regime. Its thresholds are not calibrated and cannot be used as a probability or trade gate.

Multi-timeframe aggregation is pending. It must use completed bars only, preserve each timeframe's availability timestamp, and avoid treating the same underlying price move across timeframes as independent evidence.

### 3.6 Derivatives and liquidity context

Funding, Open Interest, basis, liquidation flow, trades, and order-book depth are not yet integrated into the v0.2 analytical observations. They must retain venue/contract scope and REAL / PROXY / UNAVAILABLE provenance.

OHLCV-derived levels are not equivalent to actual order-book liquidity. Liquidity zones may be labelled PROXY unless supported by qualified order-book or liquidation data.

## 4. Evidence fusion

Every observation carries:

- Module and category.
- Direction, if confirmed.
- Detection and confirmation indices.
- Independent evidence group.
- Source/data classification.
- Deterministic input/configuration fingerprint (non-cryptographic; not an authenticity mechanism).

Correlated observations must not increase independent evidence count.

Current grouping rules:

- Market structure, regime derived from the same swings, chart geometry, and level-based price-action events share 'STRUCTURE_DERIVED:U' or 'STRUCTURE_DERIVED:D'.
- Candle and impulse observations on the same bar share a 'PRICE_EVENT:<bar-index><direction>' group.
- Forming or ambiguous observations do not enter directional evidence.

Evidence-group counts are descriptive counts, not probabilities. No score is calibrated. 'NOT_CALIBRATED' and a null analytical score remain mandatory until an independently validated calibration study justifies a change.

## 5. Causality and determinism invariants

1. Only completed bars available by the explicit 'as_of' boundary are eligible.
2. Each bar must satisfy 'available_at >= open_time + interval'.
3. Duplicate, out-of-order, malformed, non-finite, or gapped series fail closed.
4. Prefix stability is tested across every prefix, not a sparse sample of prefixes.
5. A result is bound to the exact normalized input/configuration fingerprint.
6. Replaying the same immutable input and configuration must produce equivalent output.
7. No forward-fill, zero-fill, synthetic history, future data, or silent gap repair is allowed.
8. Observations are limited to a bounded recent output window; old bars may be scanned to reconstruct state but stale events are not emitted as current observations.

## 6. Versioned output contract

The v0.2 output contains:

- Schema and engine version.
- Canonical symbol and timeframe.
- Data status, error, and bars used.
- Latest eligible bar and input fingerprint.
- Chart-pattern and price-action observations.
- Bullish/bearish evidence lists.
- Independent evidence-group counts and evidence verdict.
- Calibration status, nullable analytical score, and immutable fail-closed action flags.

The output must keep:

- 'calibration_status = NOT_CALIBRATED'
- 'analytical_score = null'
- 'actionable = false'
- 'trade_execution_allowed = false'

## 7. Current implementation boundary

| Capability | Current status |
|---|---|
| Confirmed market structure and causal BOS/CHoCH | Implemented in v0.1; CI-tested |
| Descriptive regime and initial candle context | Implemented in v0.1; uncalibrated |
| Price-action event observations | Implemented in v0.2 source; synthetic tests; technical BTC/ETH sample exists but its OKX source is not V21.1-qualified for production |
| Chart geometry listed in §3.4 | Implemented in v0.2 source; synthetic fixtures pass; no confirmed chart pattern was observed in the BTC/ETH sample |
| Correlation-aware evidence fusion | Implemented in v0.2 |
| Input/configuration fingerprint and recent-output bound | Implemented in v0.2; core and observation-layer parameters included |
| Flags and pennants | Not implemented |
| Full classical candlestick catalogue | Partial; extension pending |
| Multi-timeframe evidence | Not implemented |
| Funding/OI/liquidation/order-book integration | Not implemented in this analytical layer |
| C10 consumption | Not integrated |
| Strategy authorization or actionable output | Prohibited at this stage |
| OOS performance, calibration, ablation | Not tested |

## 8. Acceptance sequence

The analytical core is not complete until all of the following are evidenced. The current v0.2 implementation is a research component, not a production-ready engine:

1. Strict C++ build and full CTest pass.
2. Positive and negative JSON Schema validation.
3. Causal/prefix-stability and malformed-data tests.
4. Synthetic fixtures for every implemented pattern/event, including forming and invalidated cases.
5. Live BTCUSDT and at least one altcoin sample from a V21.1-qualified real L1 provider path. A prior technical sample used OKX public OHLCV on a GitHub runner (run 47700266904); it proves processing on real candles only, not provider eligibility or production compliance.
6. Correlation-group tests proving no duplicate evidence inflation.
7. C10 read-only integration with exactly nine rows and no authority to create a trade.
8. Historical walk-forward and ablation studies before any analytical feature is credited with improving strategy performance.
9. No calibration or probability claim until calibration is measured OOS.

## 9. Safety and release boundary

The analytical core cannot enable a signal, bypass a risk gate, or call a provider API. It cannot access exchange accounts, private trading keys, balances, positions, or orders. All trade execution remains manual.

A completed analytical report is not a profitable strategy. A green CI run proves only the tested software contract, not predictive value.
