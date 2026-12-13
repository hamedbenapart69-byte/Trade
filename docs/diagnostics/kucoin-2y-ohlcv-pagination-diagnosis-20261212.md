# KuCoin two-year OHLCV pagination — SLRP diagnosis

**Date:** 2026-12-12  
**Probe:** main run `48987111283`  
**Status:** v1 FAIL; v2 implementation submitted for validation.  
**Production eligibility:** false; licence and geography remain unverified.

## Unchanged acceptance criteria

- Nine production assets.
- At least 730 days of closed hourly OHLCV where listing history permits.
- At least 98.0% hourly-slot coverage.
- No internal gap greater than 2 hours.
- Latest candle no older than 2 hours.
- No duplicate or invalid candle rows.

No threshold is relaxed.

## v1 result and evidence

The workflow completed successfully, but the data-quality probe returned `PARTIAL` for all nine assets:

- Passed: 0/9; partial: 9/9; failed: 0/9.
- Each asset: 7,020 unique hourly candles out of 17,520 expected.
- Coverage: 40.0685%.
- Missing slots: 10,500 per asset.
- Duplicate rows: 0; invalid rows: 0.
- Observed span: 729.958 days; listing did not limit the requested window.
- Largest observed gap: 1,083,600,000 ms (301 hours, approximately 12.54 days).
- The v1 request window was 500 hours per page.

The repeated approximately 300-hour holes are consistent with the endpoint returning roughly 200 rows from a 500-hour request window. The output is not explained by duplicate filtering, invalid OHLCV rows, or contract listing dates.

## Diagnosis

- **D3 — Implementation:** 500-hour request windows were too wide for the effective response size observed in the live run. The unreturned part of each window became a silent history gap.
- **D2 — Assumption:** KuCoin's current documentation differs by API generation. The Classic Futures Kline page documents a maximum of 500 records per query; the UTA Futures Kline documentation documents a maximum of 200. The production probe uses the Classic Futures URL, but the live response pattern is consistent with an effective cap near 200. This discrepancy remains an explicit verification item.
- **D1 — Data:** Listing history was not the cause; all nine assets had the full requested time span and no listing-limited flag.

Official references:
- Classic Futures Klines: https://www.kucoin.com/docs-new/rest/futures-trading/market-data/get-klines
- UTA Futures Klines: https://www.kucoin.com/docs-new/3473244e0

## v2 change

Use contiguous 180-hour windows, conservatively below the empirically observed 200-row response size. A 730-day interval is partitioned into 98 contiguous requests. Unit tests prove that the windows cover the complete interval without overlap or gaps and that no request exceeds the 180-hour page span.

The 98% coverage, 2-hour maximum-gap and freshness criteria remain unchanged. The live v2 probe must still pass before KuCoin can qualify for this history requirement.

## Remaining independent restrictions

The separate 30-day daily OI probe passed 9/9 and the 30-day OHLCV/funding/OI bundle passed 9/9. Those results do not qualify two-year hourly history. KuCoin remains `production_eligible=false` because licence and geographic eligibility are not verified; raw market data was not persisted and the provider is not added to the active production registry by this pagination repair.
