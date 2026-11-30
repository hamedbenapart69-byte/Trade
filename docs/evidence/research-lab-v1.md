# Research Lab v1 — 9-asset universe (research only, Python = auxiliary)

**Data (VERIFIED real, not synthetic):** `market-data` branch, `datasets/stage1b/lrt15m/base/*_15m.parquet`; 9 frozen assets; 70,080 × 15m bars each (2024-11-10 → 2026-11-09); 0 gaps, 0 duplicates, 0 OHLC violations. Source column mixes `BINANCE_VISION_KLINES` and `OKX_PUBLIC_SWAP_CANDLE` (venue mix = disclosed caveat). Resampled to 4h (complete bars only).
**Protocol:** 24 pre-registered configs (Ichimoku ±MTF filter, trend-pullback, cross-sectional relative strength). Select on IS (first 365d) by Sharpe; report OOS (last 365d). Entry = next bar open; 0.06%/side; stops intrabar, gap-aware. **Funding: UNAVAILABLE for this history, not modelled.**
**Gates (unchanged):** OOS WR>50%, PF>1.40, PBO<0.40 (CSCV, S=16), DSR_Z>1.00 (Bailey–López de Prado, N=24 trials).

| Family | Selected (IS) | OOS Sharpe | OOS WR | OOS PF | DSR_Z | PBO | Gates |
|---|---|---|---|---|---|---|---|
| Ichimoku 4h | (9,26,52)+1d filter, 4×ATR stop | -0.10 | 25.6% | 0.975 | -1.49 | 0.04 | **FAILED** |
| Trend pullback | RSI45, 3×ATR | 0.13 | 73.6% | 1.023 | -1.26 | 0.47 | **FAILED** |
| Relative strength | 14d, top/bottom 3 | -0.91 | 43.7% | 0.835 | -2.33 | 0.34 | **FAILED** |
| All 24 pooled | relstrength 14d/3 | -0.91 | 43.7% | 0.835 | -2.33 | 0.47 | **FAILED** |

Benchmark OOS (equal-weight buy&hold, no costs): -46.0%. No strategy passes → **HONEST STOP for these hypotheses; signals remain disabled.** Not a PASS for anything; no rejected family (LRT/NMT/VTM) was reused.
**Limits:** IS/OOS single split (not rolling WF); daily-sum portfolio returns; funding/OI/CVD not tested (OKX derivatives history ≈30d); OOS window is a bear market. Engine mechanics covered by FIXTURE tests (`research/lab/test_lab.py`, synthetic arrays, not market evidence).
Repeat: `python3 -I research/lab/lab.py <dir_with_9_parquets> out.json`.
