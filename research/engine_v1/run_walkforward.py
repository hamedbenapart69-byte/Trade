"""Engine V1 walk-forward (pre-registered; run ONCE; all configs retained; no re-tuning).

Usage: python research/engine_v1/run_walkforward.py <proc_dir> <out.json>

Gates are the UNCHANGED project gates: WR>0.5, PF>1.40, PBO<0.40 (CSCV S=16, per family),
DSR_Z>1.0 (N=52 trials, a LOWER BOUND, finding F-014). Added (never relaxing) requirements from the
pre-registration: >=150 OOS trades, PF>1.20 at +0.03%/side extra cost, regime breadth, top-5% trade
concentration <60% of gross profit. Result statements apply to the 9-symbol survivor universe only.
"""
import hashlib
import json
import math
import os
import sys

import numpy as np
import pandas as pd

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import engines as E  # noqa: E402
import lab  # noqa: E402
import wf  # noqa: E402  (windows(), trade_metrics, window_metrics, daily_compound, clean)
from lab import SYMS, dsr_z, pbo_cscv, sharpe  # noqa: E402

N_TRIALS = 52          # 38 Lab V3 + 14 new (lower bound; global count UNAVAILABLE, F-014)
MIN_OOS_TRADES = 150
STRESS_EXTRA_COST = 0.0003


def sha256_file(p):
    return hashlib.sha256(open(p, "rb").read()).hexdigest()


def load(d):
    return {s: pd.read_parquet(f"{d}/{s}USDT_4h.parquet") for s in SYMS}


def stitched_for_family(runners, ids, wins, btc):
    """Per window: select the config with the best TRAIN Sharpe in the family, trade it OOS."""
    stitched, trades, rows, reg = [], [], [], {}
    for w in wins:
        cand = {}
        for i in ids:
            dr, _ = runners[i][2](True, w["train_start"], w["train_end"], True)
            td = wf.daily_compound(dr)
            cand[i] = td[(td.index >= w["train_start"]) & (td.index < w["train_end"])]
        best = max(ids, key=lambda i: sharpe(cand[i]))
        dr, tr = runners[best][2](True, w["test_start"], w["test_end"], True)
        td = wf.daily_compound(dr)
        td = td[(td.index >= w["test_start"]) & (td.index < w["test_end"])]
        stitched.append(td)
        trades.extend(tr)
        b = btc[(btc.index >= w["test_start"]) & (btc.index < w["test_end"])]
        btc_ret = float(b.iloc[-1] / b.iloc[0] - 1) if len(b) > 1 else 0.0
        regime = "bull" if btc_ret > 0.20 else "bear" if btc_ret < -0.20 else "sideways"
        tm = wf.trade_metrics(tr)
        rows.append(dict(test_start=str(w["test_start"]), test_end_exclusive=str(w["test_end"]),
                         selected=runners[best][0], train_sharpe=sharpe(cand[best]),
                         test_ret=float((1 + td).prod() - 1), trades=tm["n"], wr=tm["wr"], pf=tm["pf"],
                         btc_ret=btc_ret, regime=regime))
        reg.setdefault(regime, []).append((td, tr))
    return pd.concat(stitched).sort_index(), trades, rows, reg


def concentration(trades):
    r = np.array([t[3] for t in trades], dtype=float)
    r = r[np.isfinite(r)]
    gp = r[r > 0].sum()
    if len(r) == 0 or gp <= 0:
        return None
    k = max(1, int(math.ceil(0.05 * len(r))))
    return float(np.sort(r)[::-1][:k].clip(min=0).sum() / gp)


def evaluate(D, runners, fams, wins, btc):
    fixed_cols, fixed_trades = {}, {}
    for i, (_, _, fn) in enumerate(runners):
        dr, tr = fn(True, wf.FIRST_TEST, wf.WF_END, True)
        fixed_cols[i] = wf.daily_compound(dr)
        fixed_trades[i] = tr
    fixed = pd.DataFrame(fixed_cols).fillna(0.0)
    span = fixed[(fixed.index >= wf.FIRST_TEST) & (fixed.index < wf.WF_END)]
    var_sr = float(np.var([sharpe(span[i]) / math.sqrt(365) for i in span.columns]))
    out = {"retained_configs": [], "families": {}}
    for i, (name, eng, _) in enumerate(runners):
        tm = wf.trade_metrics(fixed_trades[i])
        out["retained_configs"].append(dict(
            name=name, engine=eng, span_sharpe=sharpe(span[i]), span_ret=float((1 + span[i]).prod() - 1),
            trades=tm["n"], WR=tm["wr"], PF=tm["pf"], expectancy=tm["exp"]))
    for fam, ids in fams.items():
        o, trades, rows, reg = stitched_for_family(runners, ids, wins, btc)
        tm = wf.trade_metrics(trades)
        z = dsr_z(o.mean() / o.std() if o.std() > 0 else 0, len(o), N_TRIALS, max(var_sr, 1e-9),
                  float(o.skew()), float(o.kurt() + 3))
        pbo = pbo_cscv(span[ids].values)
        gates = {"WR>0.5": bool(tm["wr"] is not None and tm["wr"] > 0.5),
                 "PF>1.4": bool(tm["pf"] is not None and tm["pf"] > 1.4),
                 "PBO<0.4": bool(pbo < 0.4), "DSR_Z>1": bool(z > 1)}
        byreg = {}
        for regime, items in reg.items():
            rr = pd.concat([x[0] for x in items]).sort_index()
            tt = [t for x in items for t in x[1]]
            byreg[regime] = dict(windows=len(items), **wf.window_metrics(rr, tt, fam))
        # robustness (additive requirements)
        old = lab.COST
        lab.COST = old + STRESS_EXTRA_COST
        try:
            _, st_trades, _, _ = stitched_for_family(runners, ids, wins, btc)
        finally:
            lab.COST = old
        st_pf = wf.trade_metrics(st_trades)["pf"]
        pos_regimes = sum(1 for v in byreg.values() if v.get("ret", 0) > 0)
        conc = concentration(trades)
        robust = {
            f"trades>={MIN_OOS_TRADES}": bool(tm["n"] >= MIN_OOS_TRADES),
            "slippage_stress_PF>1.2": bool(st_pf is not None and st_pf > 1.2),
            "regime_breadth(>=2_positive_regimes)": bool(pos_regimes >= 2),
            "top5pct_trade_share<0.60": bool(conc is not None and conc < 0.60),
        }
        overall = wf.window_metrics(o, trades, fam)
        overall.update(DSR_Z=z, PBO=pbo, GATES=gates, ROBUSTNESS=robust, stress_PF=st_pf,
                       top5pct_trade_share=conc, positive_regimes=pos_regimes,
                       PASS_GATES=all(gates.values()),
                       PASS_ALL=all(gates.values()) and all(robust.values()),
                       windows_profitable=f"{sum(x['test_ret'] > 0 for x in rows)}/{len(rows)}")
        out["families"][fam] = dict(stitched=overall, by_regime=byreg, windows=rows)
    return out


def main(d, out_path):
    prereg = os.path.join(HERE, "..", "..", "docs", "design", "engine-v1-preregistration.json")
    D = load(d)
    runners = E.all_runners(D)
    fams = {e: [i for i, r in enumerate(runners) if r[1] == e] for e in E.GRID}
    wins = wf.windows()
    assert len(wins) == 17 and len(runners) == 14
    res = evaluate(D, runners, fams, wins, D["BTC"].close)
    meta = dict(
        protocol=dict(n_windows=len(wins), train_months=wf.TRAIN_M, embargo_days=wf.EMBARGO_D, test_months=wf.TEST_M,
                      first_test=wf.FIRST_TEST, wf_end=wf.WF_END, cost_per_side=lab.COST, n_trials=N_TRIALS,
                      n_trials_note="LOWER BOUND; global trial count UNAVAILABLE (F-014)",
                      universe=SYMS, universe_note="survivor universe; no generalisation beyond it (F-011)"),
        hashes=dict(preregistration_sha256=sha256_file(prereg),
                    engines_py_sha256=sha256_file(os.path.join(HERE, "engines.py")),
                    run_walkforward_py_sha256=sha256_file(os.path.join(HERE, "run_walkforward.py")),
                    lab_py_sha256=sha256_file(os.path.join(HERE, "..", "lab", "lab.py")),
                    data_sha256={s: sha256_file(f"{d}/{s}USDT_4h.parquet") for s in SYMS}),
        holdout="2026-04-01..2026-10-31 COMPROMISED; not used",
        signals_enabled=False, order_execution_enabled=False)
    json.dump(wf.clean(dict(meta=meta, **res)), open(out_path, "w"), indent=1)
    print("N windows", len(wins), "N configs", len(runners), "N trials (DSR)", N_TRIALS)
    for c in res["retained_configs"]:
        print("CONFIG", c["name"], {k: (round(v, 4) if isinstance(v, float) else v) for k, v in c.items() if k not in ("name", "engine")})
    for f, v in res["families"].items():
        s = v["stitched"]
        print("FAMILY", f, "trades", s["trades"], "WR", s["WR"], "PF", s["PF"], "PBO", s["PBO"], "DSR_Z", s["DSR_Z"],
              "GATES", s["GATES"], "ROBUST", s["ROBUSTNESS"], "stressPF", s["stress_PF"], "PASS_ALL", s["PASS_ALL"])
        print("REGIMES", f, {k: {"windows": x["windows"], "ret": x["ret"], "trades": x["trades"]} for k, x in v["by_regime"].items()})
    print("ENGINE_V1_VERDICT", {f: v["stitched"]["PASS_ALL"] for f, v in res["families"].items()})


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
