# Innovation Protocol 1 — Data Expansion (RESEARCH_ONLY)

Initial live data run: 46385408061
Artifact: 15359953460
Artifact file: data/okx-nine-asset-derivatives-30d.json
Quality status printed by the fetch job: PASS
Classification: RESEARCH_ONLY
Window: 2026-10-31 08:00 UTC through 2026-11-30 08:00 UTC
Source: OKX public derivatives endpoints
Instruments: the exact nine approved USDT perpetual swaps
Raw artifact SHA256: d31ecd91ea6bd56b0983b8c2df21afddbcf6dd10922ebdedadad0c5ff33c7e01
Content SHA256: 0f93ae131fdd29bd37ed48caaf8c1d6eaa1042e29ee335ab5f8391293ae73154

## Data acceptance

- Funding history: 90 records per instrument; 810 total.
- Observed funding settlement interval: 8 hours for all nine instruments over this sample.
- Realized funding rate field: present for all 810 records.
- Open interest: 720 one-hour observations per instrument; 6,480 total.
- OI coverage: 100% per instrument; zero hourly gaps, zero duplicate timestamps, zero invalid rows.
- Provider-supplied OI USD field: present in all 6,480 observations. No USD OI was synthesized.
- Latest OI observation age at fetch time: 1.885 hours.
- Quality gate: PASS for all nine instruments.
- No API keys, trading account permissions, order endpoints, or order execution used.

Endpoints:
- GET /api/v5/public/funding-rate-history
- GET /api/v5/rubik/stat/contracts/open-interest-history?period=1H

Official API reference: https://www.okx.com/docs-v5/en/

## Descriptive diagnostics — not strategy performance

Funding statistics use the provider's realizedRate values; one basis point (bp) = 0.01%.

| Asset | Mean realized funding (bp/settlement) | Positive settlements | OI USD start-to-end change |
|---|---:|---:|---:|
| BTC | +0.4256 | 78.9% | -28.04% |
| ETH | +0.1045 | 61.1% | -17.84% |
| SOL | +0.1770 | 67.8% | -39.22% |
| BNB | +0.3483 | 75.6% | -48.58% |
| XRP | +0.2610 | 71.1% | -44.86% |
| DOGE | +0.2948 | 73.3% | -36.06% |
| ADA | +0.0620 | 56.7% | -26.64% |
| LINK | +0.4497 | 78.9% | -25.78% |
| AVAX | -0.2105 | 41.1% | -29.79% |

OI changes are OKX venue-specific and must not be interpreted as global market OI changes. These 30-day descriptive patterns do not establish predictive value, causality, or trading edge. Funding intervals can change in production; the observed 8-hour interval is specific to this window.

## Innovation Protocol decision

- Data Expansion experiment: PASS for acquisition and quality only.
- Predictive utility: NOT TESTED.
- Strategy acceptance: NOT TESTED.
- Stage 2: UNCHANGED; no provider-federation promotion.
- Next experiment: Timeframe Shift (4H and 1D) using the same locked 9-asset OHLCV dataset, without parameter tuning. Funding/OI can be used only as descriptive context until a preregistered independent experiment establishes predictive utility.
- No V4 strategy version is created.
