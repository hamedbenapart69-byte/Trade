# Analytical flags and pennants v0.3

**Status:** research-only OHLCV geometry.  
**Calibration:** NOT_CALIBRATED.  
**Actionability:** false.  
**Execution:** prohibited.

## Classification

The detector distinguishes a flag or pennant from a generic triangle only when a qualifying directional pole precedes the consolidation.

- Bullish pole: confirmed swing low to a later confirmed swing high.
- Bearish pole: confirmed swing high to a later confirmed swing low.
- Pole height: at least 2.5 ATR and at least the existing configured minimum pattern height.
- Consolidation: three latest confirmed swing highs and three latest confirmed swing lows after the pole endpoint.
- Maximum retracement: 50% of pole height.
- Consolidation width: no more than 60% of pole height.
- All line fits must remain within the existing ATR-scaled fit tolerance.

## Flag geometry

- Bullish flag: upper and lower boundaries both slope down and remain approximately parallel.
- Bearish flag: upper and lower boundaries both slope up and remain approximately parallel.
- Width must remain within 40%–120% of the initial channel width.

## Pennant geometry

- Upper boundary slopes down; lower boundary slopes up.
- The channel must converge to no more than 75% of its initial width.
- Expected breakout direction follows the preceding pole, not a guessed candle color.

## State machine

- `FORMING`: geometry exists but no close has broken the expected boundary.
- `CONFIRMED`: a completed close crosses the expected channel boundary.
- `INVALIDATED`: price closes through the opposite boundary before confirmation, the channel lines cross, or a later close breaks the opposite boundary after confirmation.
- Forming observations have direction `NONE`; confirmation and invalidation indices are causal and bounded by bars available at `as_of`.

A qualifying pennant suppresses a duplicate `SYMMETRICAL_TRIANGLE` label for the same formation. A triangle with excessive retracement or no qualifying pole remains a triangle.

## Parameter and evidence discipline

No new tunable parameters are added. The detector reuses the existing five observation-layer parameters. Fixed geometry thresholds are descriptive conventions, not optimized values. Same-structure evidence continues to be grouped so one formation cannot count as multiple independent signals.

## Validation

Synthetic C++ fixtures cover bullish/bearish flags and pennants, forming state, expected breakout confirmation, opposite-boundary invalidation, generic-triangle distinction, and same-as-of prefix invariance when future breakout bars are appended.

## Limitations

These observations are not proof of predictive edge. Volume confirmation, multi-timeframe agreement, derivatives context, liquidity zones, broader regime restrictions, calibration and out-of-sample validation remain separate requirements. No strategy or release gate is affected.
