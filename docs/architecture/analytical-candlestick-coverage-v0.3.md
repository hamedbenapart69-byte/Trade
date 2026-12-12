# Analytical candlestick coverage v0.3

**Status:** research-only observation layer.  
**Calibration:** NOT_CALIBRATED.  
**Actionability:** false.  
**Execution:** prohibited.

## Scope

This increment extends the C++ analytical core's latest-completed-bar catalogue. It does not create entries, stops, targets, trade permissions or a strategy. A candle pattern is only a geometrical observation; directional evidence is admitted only when the pattern is near a confirmed swing context.

## Pattern catalogue

### Single-candle
- Doji
- Hammer / Hanging Man
- Inverted Hammer / Shooting Star
- Bullish / Bearish Marubozu
- Inside Bar / Outside Bar (neutral geometry)

### Two-candle
- Bullish / Bearish Engulfing
- Bullish / Bearish Harami
- Bullish Piercing Line / Bearish Dark Cloud Cover
- Tweezer Top / Tweezer Bottom

### Three-candle
- Morning Star / Evening Star
- Three White Soldiers / Three Black Crows

## Fixed descriptive geometry

These are fixed detection conventions, not optimized parameters or probability estimates.

- Harami: prior body ratio at least 0.55; current body ratio at most 0.30; current real body fully inside the prior real body; opposite candle direction.
- Piercing / Dark Cloud: opposite-color second candle; close crosses the prior body midpoint but does not fully cross the prior open; opening-gap tolerance is 0.05 ATR to accommodate continuous 24/7 markets.
- Tweezer: opposite-color candles; corresponding highs or lows differ by at most 0.10 ATR; each real body is at least 0.30 of its candle range.
- Morning / Evening Star: first and third body ratios at least 0.55; middle body ratio at most 0.30 and its full range remains inside the first candle's range; third close crosses the first body's midpoint but does not fully engulf the first open.
- Three Soldiers / Crows: three same-direction candles; each body ratio at least 0.55; closes progress monotonically; each later open lies within the prior real body; the wick opposing the move is at most 0.25 of each candle's range.

## Context and evidence controls

- Only bars with `available_at_ms <= as_of_ms` are considered.
- Pattern context is measured against already-confirmed swing points only.
- Bullish patterns require `AT_SWING_LOW`; bearish patterns require `AT_SWING_HIGH`.
- A pattern spanning both a nearby swing high and swing low is `AMBIGUOUS` and cannot become directional evidence.
- A geometrically detected pattern outside the matching context remains visible as an observation but is not admitted as directional evidence.
- All same-bar candle observations in the same direction share one `PRICE_EVENT` evidence group. Multiple names do not multiply independent evidence.
- `strength` is a bounded geometry heuristic, never a calibrated confidence or win probability.

## Validation

The C++ test suite includes:
- positive fixtures for each new pattern;
- negative fixtures for failed midpoint/body/tolerance/sequence rules;
- forming-state checks (a three-candle pattern is not emitted before its third completed candle);
- invalidation/staleness check (a completed pattern is not carried as a current event after a later close breaks its range);
- confirmed-swing context checks;
- existing non-repainting, timestamp, gap, input-integrity and evidence-deduplication regressions.

## Explicitly not complete

This increment does not complete the entire chart/candlestick catalogue. Flags and pennants, additional multi-candle formations, multi-timeframe aggregation, liquidity-zone modelling, derivatives/OI/funding/liquidation fusion and calibrated predictive value remain separate work. No strategy gate or release gate is affected.
