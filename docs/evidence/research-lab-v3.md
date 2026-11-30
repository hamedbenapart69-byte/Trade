# Research Lab v3 — evidence (run 46500719065, commit 6e70bc1; Binance Vision reachable from GitHub runner: VERIFIED)
## Data coverage & provenance (VERIFIED, `research-lab-v3/quality.json`, `raw_manifest.json`)
| Symbol | Rows (4h) | First | Gap events / missing bars | Dups | OHLC violations |
|---|---|---|---|---|---|
| BTC, ETH | 14,976 | 2020-01-01 | 0 / 0 | 0 | 0 |
| BNB / XRP / ADA / LINK | 14,734 / 14,914 / 14,794 / 14,878 | 2020-02…2020-01 | 0/0 (XRP 2/30) | 0 | 0 |
| DOGE / SOL / AVAX | 13,828 / 13,403 / 13,379 | 2020-07 / 2020-09 / 2020-09 | SOL 2/30 | 0 | 0 |
Missing bars (SOL, XRP: 30 each) are real exchange gaps — NOT interpolated. Funding: 100% of post-listing months present for all symbols except pre-listing months. Regimes covered: 2022 bear, 2023 sideways, 2023-24 bull, 2024-26 mixed, 2025-26 decline.
## Walk-forward, 17 windows, stitched OOS (fees modeled + observed funding)
| Family | Ret | Sharpe | Trades | WR | PF | DSR_Z | PBO | Gates |
|---|---|---|---|---|---|---|---|---|
| Ichimoku | +26% | 0.35 | 3539 | 28.5% | 1.14 | -2.56 | 0.69 | FAILED |
| Pullback | -66% | -1.48 | 2930 | 67.1% | 0.73 | -6.59 | 0.22 | FAILED |
| Rel. strength | -7% | 0.07 | 403 | 46.7% | 1.18 | -3.13 | 0.81 | FAILED |
| H4 TS-mom (BTC-gated) | +82% | 0.61 | 391 | 27.9% | 1.88 | -2.01 | 0.37 | FAILED (WR, DSR) |
| H5 Donchian+compression | +39% | 0.39 | 849 | 29.4% | 1.39 | -2.47 | 0.10 | FAILED (WR, PF, DSR) |
| All 36 pooled | -13% | 0.00 | 600 | 34.5% | 1.40 | -3.27 | 0.66 | FAILED |
**Per regime** (see JSON): H4 +269% in 5 bull windows but −18% (bear) and −40% (sideways); every family loses in sideways windows. **No family passes; holdout stays UNTOUCHED; signals remain disabled. HONEST STOP for these 36 configs.**
## Missing-information feasibility
- Funding: VERIFIED ingested; cost effect measured (e.g. H4 +110%→+82%, Ichimoku +46%→+26%).
- Open interest: Vision daily `metrics` file reachable (HTTP 200 sample) — ingestion NOT_TESTED; research value UNKNOWN.
- CVD: only kline taker-buy proxy (PROXY) stored in parquet — NOT_TESTED.
- Regime classification: used for reporting; vol-compression tested via H5 filter; relative strength tested (v1).
## Limits
Slippage not separate from 0.06% fee; one config-selection rule (train Sharpe); daily-sum portfolio returns; stitched trade stats attribute trades by exit date; per-asset equal weight 1/9 (flat before listing). CMC/Coinranking not used here; eligibility not asserted.
