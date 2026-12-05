"""Engine V2 walk-forward (pre-registered; run ONCE; all configs retained; no re-tuning).

Usage: python research/engine_v2/run_walkforward_v2.py <proc_dir> <out.json>
Evaluation code, gates and robustness are IMPORTED UNCHANGED from Engine V1 (run_walkforward.evaluate);
only the DSR trial count differs (62 = 52 + 10 new configs; lower bound, F-014).
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "engine_v1"))
sys.path.insert(0, os.path.join(HERE, "..", "lab"))
import engines_v2 as E2  # noqa: E402
import run_walkforward as RW  # noqa: E402  (Engine V1 runner: evaluate/load/sha256_file)
import lab  # noqa: E402
import wf  # noqa: E402
from lab import SYMS  # noqa: E402

RW.N_TRIALS = 62


def main(d, out_path):
    prereg = os.path.join(HERE, "..", "..", "docs", "design", "engine-v2-preregistration.json")
    D = RW.load(d)
    runners = E2.all_runners(D)
    fams = {e: [i for i, r in enumerate(runners) if r[1] == e] for e in E2.GRID}
    wins = wf.windows()
    assert len(wins) == 17 and len(runners) == 10
    res = RW.evaluate(D, runners, fams, wins, D["BTC"].close)
    meta = dict(
        protocol=dict(n_windows=len(wins), train_months=wf.TRAIN_M, embargo_days=wf.EMBARGO_D, test_months=wf.TEST_M,
                      first_test=wf.FIRST_TEST, wf_end=wf.WF_END, cost_per_side=lab.COST, n_trials=RW.N_TRIALS,
                      n_trials_note="LOWER BOUND; global trial count UNAVAILABLE (F-014)",
                      universe=SYMS, universe_note="survivor universe; no generalisation beyond it (F-011)"),
        hashes=dict(preregistration_sha256=RW.sha256_file(prereg),
                    engines_v2_py_sha256=RW.sha256_file(os.path.join(HERE, "engines_v2.py")),
                    engines_v1_py_sha256=RW.sha256_file(os.path.join(HERE, "..", "engine_v1", "engines.py")),
                    run_walkforward_v1_py_sha256=RW.sha256_file(os.path.join(HERE, "..", "engine_v1", "run_walkforward.py")),
                    lab_py_sha256=RW.sha256_file(os.path.join(HERE, "..", "lab", "lab.py")),
                    data_sha256={s: RW.sha256_file(f"{d}/{s}USDT_4h.parquet") for s in SYMS}),
        holdout="2026-04-01..2026-10-31 COMPROMISED; not used",
        signals_enabled=False, order_execution_enabled=False)
    json.dump(wf.clean(dict(meta=meta, **res)), open(out_path, "w"), indent=1)
    print("N windows", len(wins), "N configs", len(runners), "N trials (DSR)", RW.N_TRIALS)
    for c in res["retained_configs"]:
        print("CONFIG", c["name"], {k: (round(v, 4) if isinstance(v, float) else v) for k, v in c.items() if k not in ("name", "engine")})
    for f, v in res["families"].items():
        s = v["stitched"]
        print("FAMILY", f, "trades", s["trades"], "WR", s["WR"], "PF", s["PF"], "PBO", s["PBO"], "DSR_Z", s["DSR_Z"],
              "GATES", s["GATES"], "ROBUST", s["ROBUSTNESS"], "stressPF", s["stress_PF"], "PASS_ALL", s["PASS_ALL"])
        print("REGIMES", f, {k: {"windows": x["windows"], "ret": x["ret"], "trades": x["trades"]} for k, x in v["by_regime"].items()})
    print("ENGINE_V2_VERDICT", {f: v["stitched"]["PASS_ALL"] for f, v in res["families"].items()})


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
