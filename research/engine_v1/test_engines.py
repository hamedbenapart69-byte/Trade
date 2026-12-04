"""Unit tests for Engine V1 (causality, window reset, cost, funding). Synthetic data ONLY (tests are
mechanics checks, never performance evidence). Run: python -I research/engine_v1/test_engines.py"""
import os
import sys

import numpy as np
import pandas as pd

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import engines as E  # noqa: E402
from lab import COST  # noqa: E402


def mk(n=1500, seed=1, start="2021-01-01"):
    rng = np.random.default_rng(seed)
    idx = pd.date_range(start, periods=n, freq="4h")
    c = 100 * np.exp(np.cumsum(rng.normal(0, 0.01, n)))
    o = np.r_[c[0], c[:-1]]
    h = np.maximum(o, c) * (1 + rng.uniform(0, 0.004, n))
    l = np.minimum(o, c) * (1 - rng.uniform(0, 0.004, n))
    fund = np.zeros(n)
    fund[::2] = rng.normal(0.0001, 0.00005, len(fund[::2]))
    return pd.DataFrame(dict(open=o, high=h, low=l, close=c, volume=1.0, fund=fund), index=idx)


def test_causality_all_signals():
    df = mk()
    D = {s: mk(seed=i + 2) for i, s in enumerate(E.SYMS)}
    D["BTC"] = df
    full_e1 = E.e1_signal(df.fund.values, 1.0)
    full_e2 = E.e2_signal(df, 0.9)
    full_e3 = E.e3_signals(D, 1.0)
    assert full_e1.any() and full_e2.any() and full_e3["ETH"].any(), "test data must exercise signals"
    for t in (400, 700, 1000, 1400):
        # future data is changed arbitrarily -> signals up to t must be unchanged
        D2 = {s: v.copy() for s, v in D.items()}
        for s in D2:
            for col in ("open", "high", "low", "close", "fund"):
                D2[s].iloc[t + 1:, D2[s].columns.get_loc(col)] *= 3.7
        assert (E.e1_signal(D2["BTC"].fund.values, 1.0)[: t + 1] == full_e1[: t + 1]).all()
        assert (E.e2_signal(D2["BTC"], 0.9)[: t + 1] == full_e2[: t + 1]).all()
        e3 = E.e3_signals(D2, 1.0)
        for s in E.SYMS:
            assert (e3[s][: t + 1] == full_e3[s][: t + 1]).all(), (s, t)


def test_e1_spike_short_and_long():
    n = 800
    idx = pd.date_range("2021-01-01", periods=n, freq="4h")
    rng = np.random.default_rng(5)
    f = np.zeros(n)
    f[::2] = rng.normal(0.0001, 0.00002, len(f[::2]))
    f[600] += 0.002  # crowding spike (settlement bar)
    f[::2][0] += 0
    sig = E.e1_signal(f, 8.0)
    assert sig[600] == -1, "extreme positive funding -> short at the spike bar"
    assert (sig[:600] == 0).all(), "no signal before the spike"
    g = -f.copy()
    assert E.e1_signal(g, 8.0)[600] == 1, "extreme negative funding -> long"


def test_e3_logic():
    idx = pd.date_range("2021-01-01", periods=400, freq="4h")
    rng = np.random.default_rng(9)

    def series(vol):
        return pd.DataFrame(dict(open=1.0, high=1.0, low=1.0,
                                 close=100 * np.exp(np.cumsum(rng.normal(0, vol, 400))),
                                 volume=1.0, fund=0.0), index=idx)
    D = {s: series(0.002) for s in E.SYMS}
    btc = D["BTC"].close.values.copy()
    btc[300:] *= 1.05  # +5% impulse at bar 300 (>> 2 sigma of 0.2% noise)
    D["BTC"].loc[:, "close"] = btc
    # ETH already moved with BTC at bar 300 -> excluded; SOL flat -> included
    eth = D["ETH"].close.values.copy(); eth[300:] = eth[299] * 1.05; D["ETH"].loc[:, "close"] = eth
    sol = D["SOL"].close.values.copy(); sol[300:] = sol[299]; D["SOL"].loc[:, "close"] = sol
    sg = E.e3_signals(D, 2.0)
    assert sg["BTC"].sum() == 0, "BTC itself is never traded"
    assert sg["SOL"][300] == 1, "non-moving alt gets the BTC direction"
    assert sg["ETH"][300] == 0, "alt that already moved is excluded"


def test_latch_window_reset_hold_and_no_overlap():
    sig = np.zeros(100, dtype=int)
    sig[10] = 1   # before the window -> must NOT leak in
    sig[50] = -1
    sig[52] = 1   # fires during an open trade -> ignored
    pos = E.latch(sig, hold=6, first=40)
    assert pos[:49].sum() == 0, "pre-window signal must not leak"
    assert (pos[50:56] == -1).all() and pos[56] == 0, "held exactly 6 bars, then flat"
    assert (pos[57:] == 0).all(), "signal during open trade ignored"
    # signal at first-1 is legitimate (decided at the close of the bar just before the window)
    sig2 = np.zeros(100, dtype=int); sig2[39] = 1
    assert E.latch(sig2, 4, 40)[39] == 1


def flat_df(n=200, f=0.0):
    idx = pd.date_range("2022-01-01", periods=n, freq="4h")
    fund = np.zeros(n); fund[:] = f
    return pd.DataFrame(dict(open=100.0, high=100.0, low=100.0, close=100.0, volume=1.0, fund=fund), index=idx)


def test_cost_exact_round_trip():
    df = flat_df()
    sig = np.zeros(len(df), dtype=int); sig[50] = 1
    br, tr = E._run_symbol(df, sig, hold=6, stop_mult=None, fund=True, start=1, end=None, close_at_end=True)
    assert len(tr) == 1
    ent, ext, sg, ret = tr[0]
    assert ent == df.index[51] and ext == df.index[57], "entry next open; exit after exactly 6 bars"
    assert abs(ret - (-2 * COST)) < 1e-12, "flat price, no funding -> exactly two sides of cost"


def test_funding_applies_to_held_bars_not_entry_bar():
    f = 0.0002
    df = flat_df(f=f)
    sig = np.zeros(len(df), dtype=int); sig[50] = 1
    _, tr = E._run_symbol(df, sig, 6, None, True, 1, None, True)
    # long pays f on each of the 6 held bars after the entry bar (entry bar excluded)
    assert abs(tr[0][3] - (-2 * COST - 6 * f)) < 1e-12, tr
    sig2 = np.zeros(len(df), dtype=int); sig2[50] = -1
    _, tr2 = E._run_symbol(df, sig2, 6, None, True, 1, None, True)
    assert abs(tr2[0][3] - (-2 * COST + 6 * f)) < 1e-12, "short receives funding"
    _, tr3 = E._run_symbol(df, sig, 6, None, False, 1, None, True)
    assert abs(tr3[0][3] - (-2 * COST)) < 1e-12, "fund disabled -> no funding"


def test_window_end_force_close_and_no_prewindow_entry():
    df = flat_df()
    sig = np.zeros(len(df), dtype=int); sig[30] = 1; sig[98] = 1
    # window [60, 100): the signal at 30 must not enter; the one at 98 is force-closed at window end
    br, tr = E._run_symbol(df, sig, 18, None, True, 60, 100, True)
    assert len(tr) == 1
    assert tr[0][0] == df.index[99] and tr[0][1] == df.index[99], "closed on the window's last bar"
    assert all(t[0] >= df.index[60] and t[1] <= df.index[99] for t in tr)
    assert (br[:60] == 0).all() and (br[100:] == 0).all(), "nothing outside the window"


def test_atr_stop_exact_fill():
    n = 200
    idx = pd.date_range("2022-01-01", periods=n, freq="4h")
    o = np.full(n, 100.0); h = np.full(n, 101.0); l = np.full(n, 99.0); c = np.full(n, 100.0)
    l[55] = 90.0  # crash through the stop on bar 55
    df = pd.DataFrame(dict(open=o, high=h, low=l, close=c, volume=1.0, fund=0.0), index=idx)
    a = E.atr(h, l, c)[50]
    sig = np.zeros(n, dtype=int); sig[50] = 1
    _, tr = E._run_symbol(df, sig, 18, 2.0, True, 1, None, True)
    assert len(tr) == 1 and tr[0][1] == idx[55]
    stop = 100.0 - 2.0 * a
    assert abs(tr[0][3] - ((stop / 100.0 - 1) - 2 * COST)) < 1e-12, tr


def test_stop_is_applied_and_runner_shapes():
    df = mk(600, seed=3)
    D = {s: mk(600, seed=i + 10) for i, s in enumerate(E.SYMS)}
    for name, eng, fn in E.all_runners(D):
        port, trades = fn(True, 130, 500, True)
        assert len(port) == 600 and all(t[0] >= D["BTC"].index[130] for t in trades)
    assert [len(v) for v in E.GRID.values()] == [6, 4, 4], "pre-registered grid sizes"


if __name__ == "__main__":
    for name, fn in list(globals().items()):
        if name.startswith("test_") and callable(fn):
            fn()
            print("PASS", name)
    print("ENGINE_V1_TESTS=PASS")
