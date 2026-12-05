"""Mechanics tests for Engine V2 (synthetic data ONLY; not performance evidence).
Run: python -I research/engine_v2/test_engines_v2.py"""
import os
import sys

import numpy as np
import pandas as pd

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import engines_v2 as E  # noqa: E402


def mk(n=2400, seed=1):
    rng = np.random.default_rng(seed)
    idx = pd.date_range("2021-01-01", periods=n, freq="4h")
    c = 100 * np.exp(np.cumsum(rng.normal(0, 0.01, n)))
    o = np.r_[c[0], c[:-1]]
    h = np.maximum(o, c) * (1 + rng.uniform(0, 0.004, n))
    l = np.minimum(o, c) * (1 - rng.uniform(0, 0.004, n))
    vol = rng.uniform(80, 120, n)
    tb = vol * np.clip(rng.normal(0.5, 0.12, n), 0.02, 0.98)
    fund = np.zeros(n)
    fund[::2] = rng.normal(0.0001, 0.00005, len(fund[::2]))
    return pd.DataFrame(dict(open=o, high=h, low=l, close=c, volume=vol, taker_buy_base=tb, fund=fund), index=idx)


def mkD():
    D = {s: mk(seed=i + 3) for i, s in enumerate(E.SYMS)}
    return D


def test_imbalance_formula():
    df = pd.DataFrame(dict(volume=[10.0, 10.0, 10.0, 0.0], taker_buy_base=[10.0, 0.0, 5.0, 0.0]))
    imb = E.imbalance(df).values
    assert imb[0] == 1.0 and imb[1] == -1.0 and imb[2] == 0.0 and np.isnan(imb[3])


def test_zscore_uses_only_prior_bars():
    x = np.random.default_rng(0).normal(size=600)
    z = E.zscore_prior(x).values
    x2 = x.copy()
    x2[400:] *= 9
    z2 = E.zscore_prior(x2).values
    assert np.allclose(z[:400], z2[:400], equal_nan=True)  # future change cannot alter the past
    x3 = x.copy()
    x3[450] = 1e6  # the bar itself is not in its own baseline: z[450] reflects the spike
    assert E.zscore_prior(x3).values[450] > 100


def test_causality_signals():
    D = mkD()
    full4 = E.e4_signal(D["BTC"], 1.0)
    full5 = E.e5_signal(D, 1.0)
    assert full4.any() and full5.any(), "synthetic data must exercise the signals"
    assert (full4 == 1).any() and (full4 == -1).any() and (full5 == 1).any() and (full5 == -1).any()
    for t in (500, 900, 1500, 2200):
        D2 = {s: v.copy() for s, v in D.items()}
        for s in D2:
            for col in ("open", "high", "low", "close", "volume", "taker_buy_base"):
                D2[s].iloc[t + 1:, D2[s].columns.get_loc(col)] *= 3.1
        assert (E.e4_signal(D2["BTC"], 1.0)[: t + 1] == full4[: t + 1]).all()
        assert (E.e5_signal(D2, 1.0)[: t + 1] == full5[: t + 1]).all()


def test_e4_direction_logic():
    df = mk(seed=9)
    z = E.zscore_prior(E.imbalance(df).values).values
    sig = E.e4_signal(df, 1.5)
    o, c = df.open.values, df.close.values
    assert ((sig == -1) <= ((z >= 1.5) & (c <= o))).all()
    assert ((sig == 1) <= ((z <= -1.5) & (c >= o))).all()


def test_runner_window_reset_and_no_leak():
    D = mkD()
    fn = E.make_runner(D, "E4", dict(Z=1.0, hold=3))
    s, e = 1200, 1800
    br, tr = fn(True, s, e, True)
    idx = D["BTC"].index
    assert br[idx[:s - 1]].abs().sum() == 0, "no returns before the window opens"
    assert all(t[0] >= idx[s - 1] and t[1] <= idx[e - 1] + pd.Timedelta(hours=4) for t in tr), "trades stay inside window"
    assert len(tr) > 0


def test_costs_reduce_result():
    D = mkD()
    import lab
    fn = E.make_runner(D, "E5", dict(Z=1.0, hold=6))
    r0 = fn(False, 300, 2300, True)[0].sum()
    old = lab.COST
    lab.COST = old + 0.003
    try:
        r1 = fn(False, 300, 2300, True)[0].sum()
    finally:
        lab.COST = old
    assert r1 < r0


if __name__ == "__main__":
    fails = 0
    for name, f in sorted(globals().items()):
        if name.startswith("test_") and callable(f):
            try:
                f()
                print("PASS", name)
            except Exception as ex:  # noqa: BLE001
                fails += 1
                print("FAIL", name, repr(ex))
    print("ENGINE_V2_TESTS", "PASS" if not fails else "FAIL")
    sys.exit(1 if fails else 0)
