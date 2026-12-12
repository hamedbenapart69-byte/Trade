# Analytical Core — Technical Live Sample Evidence

**Classification:** TECHNICAL_SAMPLE_ONLY / NOT V21.1 PRODUCTION-QUALIFIED  
**Workflow run:** [47700266904](https://github.com/hamedbenapart69-byte/Trade/actions/runs/47700266904)  
**Tested commit:** `fc3bfe2854476ae946e3bbc3a0d277e02e449dc9`  
**Workflow:** C++ Analytical Core Live BTC/ETH Sample  
**Runtime:** GitHub Actions runner  
**Timeframe:** 1h  
**Raw OHLCV persisted in artifact:** false  
**Signal generation:** disabled  
**Order execution:** disabled

## Observed output

| Field | BTCUSDT | ETHUSDT |
|---|---:|---:|
| Completed bars used | 17,532 | 17,532 |
| Confirmed chart-pattern observations | 0 | 0 |
| Price-action observations | 43 | 41 |
| Bullish evidence groups | 3 | 4 |
| Bearish evidence groups | 7 | 5 |
| Evidence verdict | CONFLICTING_EVIDENCE | CONFLICTING_EVIDENCE |
| Calibration | NOT_CALIBRATED | NOT_CALIBRATED |
| Actionable | false | false |
| Trade execution allowed | false | false |

The workflow's analytical build, full CTest suite, both JSON Schema validations, and sample-generation steps completed successfully. The C++ suite reported 20/20 CTest targets passing; the analytical-core test executable reported 63 checks with zero failures and the observations test executable reported 32 checks with zero failures.

## Source qualification limitation

The live-sample workflow collected the input snapshot using the legacy `market_pipeline --collect-okx` route. The provider registry in the Stage 2 branch records OKX's detailed geography status as `BLOCKED_BY_OFFICIAL_TERMS_IRAN` and its provider-license scope as requiring review, despite separate top-level owner-acceptance fields.

Under V21.1, owner risk acceptance does not establish provider contractual eligibility and cannot override an explicit provider restriction. Therefore this run demonstrates that the analytical code processed real OHLCV returned to a GitHub runner; it does **not** establish a V21.1-qualified production data path, Iran eligibility, or permission to continue using that source for production.

The workflow that repeated this unqualified OKX collection has been excluded from the current hardening branch. A new live integration test must consume data from a provider path that first passes the V21.1 license, geography, scope, freshness, and coverage requirements.

## What this evidence does not prove

- No chart pattern was confirmed in either live sample; synthetic fixtures are the only current positive pattern-confirmation evidence.
- The observed price-action counts are descriptive events, not signals or independent profitable opportunities.
- Conflicting evidence is not a directional forecast.
- No walk-forward, out-of-sample, ablation, calibration, expectancy, or strategy-performance test was performed.
- No C10 integration or Telegram delivery of analytical evidence was performed.
- This evidence does not qualify the analytical core for production or authorize actionable signals.

**Disposition:** Technical sample PASS; provider-compliance qualification, predictive validity, C10 integration, and production acceptance remain NOT_VERIFIED / NOT_TESTED.
