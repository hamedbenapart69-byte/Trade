"""Engine V2 (E4, E5): order-flow engines, pre-registered in docs/design/engine-v2-preregistration.json.

Same conventions as Engine V1 (signal at close of bar i, fill at open of bar i+1, fixed hold, no overlap,
window reset, 0.06%/side, funding modelled). Position construction and the runner core are reused from V1.
Python is research/validation only.
"""
import os
import sys

import numpy as np
import pandas as pd

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "engine_v1"))
sys.path.insert(0, os.path.join(HERE, "..", "lab"))
import engines as V1  # noqa: E402
from lab import SYMS  # noqa: E402

BASE = 180   # 30 days of 4h bars
R_BARS = 6   # 24h


def imbalance(df):
    """Aggressive buy share minus sell share of the completed bar, in [-1, 1]. NaN if volume<=0."""
    v = df["volume"].astype(float)
    return (2.0 * df["taker_buy_base"].astype(float) - v) / v.where(v > 0)


def zscore_prior(x):
    """z of x[i] against the BASE bars strictly before i."""
    s = pd.Series(np.asarray(x, dtype=float))
    base = s.shift(1)
    mu = base.rolling(BASE, min_periods=BASE).mean()
    sd = base.rolling(BASE, min_periods=BASE).std()
    return (s - mu) / sd.where(sd > 0)


def e4_signal(df, Z):
    """Flow absorption reversal: extreme aggressive flow that price did not follow -> fade it."""
    z = zscore_prior(imbalance(df).values).values
    o = df["open"].values.astype(float)
    c = df["close"].values.astype(float)
    short = (z >= Z) & (c <= o)
    long_ = (z <= -Z) & (c >= o)
    return np.where(short, -1, np.where(long_, 1, 0)).astype(int)


def e5_signal(D, Z):
    """Market-wide flow capitulation/euphoria fade. One direction applied to all symbols (on BTC's index)."""
    idx = D["BTC"].index
    M = pd.concat([imbalance(D[s]).reindex(idx) for s in SYMS], axis=1).mean(axis=1, skipna=False)
    zM = zscore_prior(M.values).values
    R = pd.concat([D[s]["close"].reindex(idx).astype(float).pct_change(R_BARS) for s in SYMS],
                  axis=1).mean(axis=1, skipna=False)
    sig6 = R.shift(1).rolling(BASE, min_periods=BASE).std()
    r = R.values
    s6 = sig6.values
    long_ = (zM <= -Z) & (r <= -1.0 * s6)
    short = (zM >= Z) & (r >= 1.0 * s6)
    return np.where(short, -1, np.where(long_, 1, 0)).astype(int)


GRID = {
    "E4": [dict(Z=z, hold=h) for z in (2.0, 2.5, 3.0) for h in (3, 6)],
    "E5": [dict(Z=z, hold=h) for z in (2.0, 2.5) for h in (6, 18)],
}


def make_runner(D, engine, p):
    if engine == "E4":
        sigs = {s: e4_signal(D[s], p["Z"]) for s in SYMS}
    elif engine == "E5":
        raw = e5_signal(D, p["Z"])
        sigs = {s: pd.Series(raw, D["BTC"].index).reindex(D[s].index).fillna(0).astype(int).values
                for s in SYMS}
    else:
        raise ValueError(engine)
    hold = p["hold"]

    def fn(fund=True, start=1, end=None, close_at_end=True):
        per = {s: V1._run_symbol(D[s], sigs[s], hold, None, fund, start, end, close_at_end) for s in SYMS}
        return V1._portfolio(D, per)

    return fn


def all_runners(D):
    out = []
    for eng, cfgs in GRID.items():
        for p in cfgs:
            name = f"{eng}:" + "_".join(f"{k}{v}" for k, v in p.items())
            out.append((name, eng, make_runner(D, eng, p)))
    return out
