# Walk-forward methodology (fixed before results; unchanged after)
- **Data:** Binance Vision USDT-M perpetual 4h klines + fundingRate monthly files, 2020-01 → 2026-10, 9 frozen assets. Raw zips verified against Vision `.CHECKSUM` (1430/1430 OK; 46 NOT_FOUND = months before listing). Raw immutable in data branch `research-data/v3-run-46500719065`; processed 4h parquet separate.
- **Windows:** train 12 months, embargo 7 days, test 3 months, step 3 months; first test 2022-01-01; 17 contiguous non-overlapping test windows to 2026-03-31. **Final holdout 2026-04-01 → 2026-10-31 is UNTOUCHED** (evaluated only if a family passes all WF gates).
- **Selection:** per window, pick the config with best train Sharpe among the family's configs (or all 36); apply to the test window; stitch test returns. Configs have fixed parameters (no fitting), so selection uses only past returns.
- **Trials / multiple testing:** all 36 configs ever tested (v1: 24, v2: 12); no new hypotheses in v3; DSR (Bailey–López de Prado, N=36) and PBO (CSCV, S=16) computed on the 2022-01 → 2026-03 span. H4/H5 failures from v2 remain in the accounting and unchanged on disk.
- **Costs:** fees 0.06%/side MODELED (slippage not separate); funding OBSERVED from Vision and charged on every bar a position is held (long pays when rate>0). No-funding results reported as sensitivity only.
- **Regime label (reporting only):** window BTC return >+20% bull, <−20% bear, else sideways.
- **Gates (unchanged):** WR>50%, PF>1.40, PBO<0.40, DSR_Z>1.00 on stitched OOS. Win rate/PF alone are not treated as evidence.
- **Repeat:** run workflow `research-lab-v3.yml` (or `ingest_vision.py` then `wf.py`; tests: `research/lab/test_*.py`).
