"""Engine V1 (E1-E3): deterministic, causal signal functions + runners.

Pre-registered in docs/design/engine-v1-preregistration.json (hash recorded in the MD).
Python = research/validation only; production stays C++ and is only built for engines that
pass walk-forward AND forward validation.

Conventions (identical to research/lab/lab.py run_pos):
  * sig[i] is decided at the CLOSE of bar i using data up to and including bar i only.
  * the fill happens at the OPEN of bar i+1; costs 0.06%/side; funding on positions held
    before the settlement bar's open; windows reset and are force-closed at window end.
"""
import os
import sys

import numpy as np
import pandas as pd

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "lab"))
import lab  # noqa: E402
from lab import SYMS, atr, bar_bounds, run_pos  # noqa: E402

BARS_PER_DAY = 6
BARS_30D = 30 * BARS_PER_DAY  # 180


# ---------------------------------------------------------------- signal functions (pure)
def e1_signal(fund, Z):
    """Funding crowding unwind. +1 long / -1 short / 0 flat, decided at bar close.

    z = (mean of the last 3 funding settlements (24h) - mean_30d) / std_30d, where the 30d
    baseline uses ONLY bars strictly before the current one. short if z>=Z, long if z<=-Z.
    """
    f = pd.Series(np.asarray(fund, dtype=float))
    m24 = f.rolling(BARS_PER_DAY, min_periods=BARS_PER_DAY).sum() / 3.0
    base = m24.shift(1)
    mu = base.rolling(BARS_30D, min_periods=BARS_30D).mean()
    sd = base.rolling(BARS_30D, min_periods=BARS_30D).std()
    z = (m24 - mu) / sd.where(sd > 0)
    return np.where(z >= Z, -1, np.where(z <= -Z, 1, 0)).astype(int)


def daily_trend_sign_by_bar(index, close):
    """Sign of the slope of the daily EMA50 as of the LAST COMPLETED day (strictly prior day).

    Daily bars are built from complete 6x4h days only. Value for every bar of day d is the
    slope between EMA50[d-1] and EMA50[d-2]  -> never uses data from day d itself.
    """
    s = pd.Series(np.asarray(close, dtype=float), index=index)
    g = s.resample("1D")
    daily = g.last()[g.count() == BARS_PER_DAY]
    ema = daily.ewm(span=50, adjust=False).mean()
    slope = ema.diff()
    prior = slope.shift(1, freq="1D")  # value known after day d-1 completes, usable on day d
    day = pd.Series(index.normalize(), index=index)
    out = prior.reindex(day.values).values
    return np.sign(out)


def e2_signal(df, R):
    """Volatility compression -> expansion breakout in the direction of the daily trend."""
    c = df["close"].values.astype(float)
    h = pd.Series(df["high"].values.astype(float))
    l = pd.Series(df["low"].values.astype(float))
    ret = pd.Series(np.log(c)).diff()
    rv24 = ret.rolling(24, min_periods=24).std()
    rv120 = ret.rolling(120, min_periods=120).std()
    ratio_prev = (rv24 / rv120.where(rv120 > 0)).shift(1)
    hh = h.rolling(24, min_periods=24).max().shift(1)
    ll = l.rolling(24, min_periods=24).min().shift(1)
    trend = daily_trend_sign_by_bar(df.index, c)
    comp = (ratio_prev <= R).values
    up = comp & (c > hh.values) & (trend > 0)
    dn = comp & (c < ll.values) & (trend < 0)
    return np.where(up, 1, np.where(dn, -1, 0)).astype(int)


def e3_signals(D, K):
    """BTC lead-lag laggard catch-up. Returns {symbol: sig array on BTC's index}; BTC is not traded.

    Trigger: |r_btc| >= K * sigma_30d (sigma from the 180 bars strictly before the bar).
    Trade each alt whose same-bar return in the BTC direction is < 0.3*|r_btc|, in BTC's direction.
    """
    idx = D["BTC"].index
    btc = D["BTC"]["close"].reindex(idx).astype(float)
    r_btc = btc.pct_change()
    sigma = r_btc.shift(1).rolling(BARS_30D, min_periods=BARS_30D).std()
    trig = (r_btc.abs() >= K * sigma.where(sigma > 0)).fillna(False).values
    direction = np.sign(r_btc.values)
    out = {}
    for s in SYMS:
        if s == "BTC":
            out[s] = np.zeros(len(idx), dtype=int)
            continue
        r_alt = D[s]["close"].reindex(idx).astype(float).pct_change().values
        lag = np.isfinite(r_alt) & ((direction * r_alt) < 0.3 * np.abs(r_btc.values))
        out[s] = np.where(trig & lag, direction, 0).astype(int)
    return out


# ---------------------------------------------------------------- position construction
def latch(sig, hold, first):
    """Turn event signals into a fixed-hold position array, starting flat at the window start.

    Entry fills at the open of bar i+1 (sig decided at i); the position is held `hold` bars and
    exits at the open of bar i+1+hold. Signals that fire while a trade is open are ignored and the
    scan resumes after the exit bar, so trades never overlap or extend. Only sig[first-1:] is read:
    nothing decided before the window opens leaks into it.
    """
    n = len(sig)
    pos = np.zeros(n)
    i = max(first - 1, 0)
    while i < n:
        s = int(sig[i])
        if s != 0:
            end = min(n, i + hold)
            pos[i:end] = s
            i += hold + 1
        else:
            i += 1
    return pos


def _run_symbol(df, sig, hold, stop_mult, fund, start, end, close_at_end):
    o, h, l, c = (df[x].values for x in ("open", "high", "low", "close"))
    a = atr(h, l, c)
    ls, le = bar_bounds(df.index, start, end)
    pos = latch(sig, hold, ls)
    br, tr = run_pos(o, h, l, c, pos, a, stop_mult, None,
                     df["fund"].values if fund else None, ls, le, close_at_end, df.index)
    return pd.Series(br, df.index), [(df.index[x], df.index[y], sg, r) for x, y, sg, r in tr]


def _portfolio(D, per_symbol):
    idx = D["BTC"].index
    BR = {s: v[0] for s, v in per_symbol.items()}
    T = [t for v in per_symbol.values() for t in v[1]]
    port = pd.DataFrame(BR).reindex(idx).sum(axis=1, min_count=len(SYMS)) / len(SYMS)
    return port, T


# ---------------------------------------------------------------- pre-registered grid
GRID = {
    "E1": [dict(Z=z, hold=h) for z in (2.0, 2.5, 3.0) for h in (6, 18)],
    "E2": [dict(R=r, stop=s, hold=18) for r in (0.5, 0.65) for s in (2.0, 3.0)],
    "E3": [dict(K=k, hold=h) for k in (2.0, 2.5) for h in (2, 4)],
}


def make_runner(D, engine, p):
    """Return fn(fund, start, end, close_at_end) -> (portfolio bar returns, trades)."""
    if engine == "E1":
        sigs = {s: e1_signal(D[s]["fund"].values, p["Z"]) for s in SYMS}
        hold, stop = p["hold"], None
    elif engine == "E2":
        sigs = {s: e2_signal(D[s], p["R"]) for s in SYMS}
        hold, stop = p["hold"], p["stop"]
    elif engine == "E3":
        raw = e3_signals(D, p["K"])
        sigs = {s: pd.Series(raw[s], D["BTC"].index).reindex(D[s].index).fillna(0).values
                for s in SYMS}
        hold, stop = p["hold"], None
    else:
        raise ValueError(engine)

    def fn(fund=True, start=1, end=None, close_at_end=True):
        per = {}
        for s in SYMS:
            per[s] = _run_symbol(D[s], sigs[s], hold, stop, fund, start, end, close_at_end)
        return _portfolio(D, per)

    return fn


def all_runners(D):
    out = []
    for eng, cfgs in GRID.items():
        for p in cfgs:
            name = f"{eng}:" + "_".join(f"{k}{v}" for k, v in p.items())
            out.append((name, eng, make_runner(D, eng, p)))
    return out
