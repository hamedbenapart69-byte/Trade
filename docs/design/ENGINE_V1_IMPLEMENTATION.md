# Engine V1 implementation freeze (2026-12-04)

Status: **FROZEN before the single official walk-forward run.** Any change after the run = a new registered
version with the trial count N increased (pre-registration execution_order).

| artifact | sha256 |
|---|---|
| docs/design/engine-v1-preregistration.json | `bffc05f5c005439a5929ad72bbed780a2146246f8ccfbb610acd5076a7318e49` |
| research/engine_v1/engines.py | `37f8c91c24aa3a03a070cca6d208de34f43e20d9219930bca2f1ccf84846f7f1` |
| research/engine_v1/run_walkforward.py | `624f9c106036572794c1b3fc7b1a743ef1cbaef1de79b2cc45918720851b650a` |

Implementation notes (no hypothesis, grid, gate or threshold changed):
- E1 funding history: the OKX swap dataset holds only ~94 days of funding, which cannot support the 17-window geometry.
  E1 therefore runs on the Lab V3 Binance Vision dataset (4h OHLCV + funding, 2020-2026; branch
  `research-data/v3-run-46500719065`), the same dataset as the 38 Lab V3 configs. OKX is not used for research history.
- Fixed-hold events are latched from the window start (nothing decided before a window leaks into it); signals during an
  open trade are ignored; trades never overlap. Entry at next open, cost 0.06%/side, funding on held bars only.
- E2 daily trend = sign of the slope of the daily EMA50 of the last COMPLETED prior day.
- Per window the best configuration of each engine by TRAIN Sharpe is traded OOS (same protocol as wf.py); all 14
  configurations are also reported over the full span (all retained). PBO is per engine; DSR uses N=52 (lower bound).
- Mechanics tests (synthetic data only): `python -I research/engine_v1/test_engines.py` -> ENGINE_V1_TESTS=PASS (9 cases).
  They are not performance evidence. A synthetic random-walk smoke run of the runner showed no edge (PF<1), as it should.
- Result statements apply to the 9-symbol survivor universe only (F-011). Holdout 2026-04-01..2026-10-31 stays COMPROMISED
  and is not used. Signals remain disabled; this work does not change release state.
