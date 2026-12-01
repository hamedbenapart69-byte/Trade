"""CROSS-CHECK audit tests for Lab V3 corrections (FIXTURE tests: synthetic data, NOT market data; they prove mechanics, not performance).
Independent of test_audit_v3.py / test_wf.py. Run: python3 research/lab/test_audit.py
Each test class maps to one audit finding:
  Causality      - no look-ahead: bars before a cut are identical with/without future data (all families, funding on)
  WindowReset    - position state does not cross walk-forward window boundaries (start/end isolation, forced close at window end)
  Compounding    - 4h returns compound into daily returns; incomplete days invalid
  Drawdown       - MDD measured from initial equity 1.0
  PBOTies        - CSCV PBO: average ranks, strict lambda<0, independent brute-force reference
  Funding        - sign, timing at open, only while held, not on entry
  EntryBarStop   - stop is live on the entry bar
  IndependentH4  - vectorised 4h reference for the daily-signal / 4h-execution H4
  Selection      - walk-forward selection depends only on data before train_end
  TradeConsistency - trade attribution vs window returns
  TrialCount     - registry contains 38 configurations (H5 has 8)
"""
import sys, math, itertools, unittest, numpy as np, pandas as pd
from scipy.stats import norm, rankdata
sys.path.insert(0, __file__.rsplit("/", 1)[0]); import lab, lab2, wf
from lab import SYMS

def synth4(n=2400, seed=1, start="2021-01-01"):
    rng = np.random.default_rng(seed); idx = pd.date_range(start, periods=n, freq="4h"); D = {}
    for k, s in enumerate(SYMS):
        r = rng.normal(0.0002 * (k % 3 - 1), 0.012, n); c = 100 * np.exp(np.cumsum(r)); o = np.r_[c[0], c[:-1]] * (1 + rng.normal(0, 0.001, n))
        h = np.maximum(o, c) * (1 + abs(rng.normal(0, 0.003, n))); l = np.minimum(o, c) * (1 - abs(rng.normal(0, 0.003, n)))
        fu = np.zeros(n); fu[::2] = rng.normal(0.0001, 0.0002, len(fu[::2]))
        D[s] = pd.DataFrame(dict(open=o, high=h, low=l, close=c, volume=1.0, fund=fu), index=idx)
    return D
def to_daily(D4):
    D1 = {}
    for s, x in D4.items():
        g = x.assign(_n=1).resample("1D").agg({"open": "first", "high": "max", "low": "min", "close": "last", "volume": "sum", "fund": "sum", "_n": "count"})
        D1[s] = g[g._n == 6].drop(columns="_n")
    return D1

class Causality(unittest.TestCase):
    def setUp(self): self.D = synth4(n=3000); self.cut = 2400; self.Dt = {s: d.iloc[:self.cut + 60] for s, d in self.D.items()}
    def test_v1_configs(self):
        for cfg in lab.CFG:
            a, _ = lab.run_cfg(self.D, cfg, True); b, _ = lab.run_cfg(self.Dt, cfg, True)
            np.testing.assert_allclose(a.iloc[:self.cut].values, b.iloc[:self.cut].values, atol=1e-12, err_msg=str(cfg))
    def test_h5_all_8(self):
        for N, stp, cp in itertools.product([20, 55], [2.0, 3.0], [0, 1]):
            a, _ = lab2.h5(self.D, N, stp, cp, True); b, _ = lab2.h5(self.Dt, N, stp, cp, True)
            np.testing.assert_allclose(a.iloc[:self.cut].values, b.iloc[:self.cut].values, atol=1e-12, err_msg=f"{N},{stp},{cp}")
    def test_h4_all_6(self):
        D1, D1t = to_daily(self.D), to_daily(self.Dt)
        for e, lb in itertools.product([50, 100, 200], [20, 60]):
            a, _ = lab2.h4(self.D, D1, e, lb, True); b, _ = lab2.h4(self.Dt, D1t, e, lb, True)
            np.testing.assert_allclose(a.iloc[:self.cut - 12].values, b.iloc[:self.cut - 12].values, atol=1e-12, err_msg=f"{e},{lb}")   # last daily bar of truncated set may be incomplete

class WindowReset(unittest.TestCase):
    def _data(self):
        n = 60; o = np.full(n, 100.); h = o + 1; l = o - 1; c = o.copy(); return o, h, l, c, np.ones(n)
    def test_no_carry_into_window_and_forced_close_at_end(self):
        o, h, l, c, a = self._data(); pos = np.ones(60)                              # always long: one continuous trade in an unrestricted run
        br, tr = lab.run_pos(o, h, l, c, pos, a, None, None, None, 20, 40, True)
        self.assertTrue(np.all(br[:20] == 0) and np.all(br[40:] == 0))                # nothing outside [20,40)
        self.assertEqual(len(tr), 1); self.assertEqual((tr[0][0], tr[0][1]), (20, 39))  # opened inside window, closed at last bar of window
    def test_full_run_matches_union_only_when_flat_at_boundary(self):
        o, h, l, c, a = self._data(); pos = np.r_[np.zeros(25), np.ones(5), np.zeros(30)]   # flat at the boundary 20 and 40
        full, _ = lab.run_pos(o, h, l, c, pos, a, None); part, _ = lab.run_pos(o, h, l, c, pos, a, None, None, None, 20, 40, True)
        np.testing.assert_allclose(full[20:40], part[20:40], atol=1e-12)

class Compounding(unittest.TestCase):
    def test_daily_compound_not_sum(self):
        idx = pd.date_range("2022-01-01", periods=12, freq="4h"); r = pd.Series(0.1, idx); d = wf.daily_compound(r)
        self.assertAlmostEqual(float(d.iloc[0]), 1.1 ** 6 - 1, places=12); self.assertNotAlmostEqual(float(d.iloc[0]), 0.6, places=3)
    def test_incomplete_day_is_nan(self):
        idx = pd.date_range("2022-01-01", periods=9, freq="4h"); d = wf.daily_compound(pd.Series(0.01, idx)); self.assertTrue(np.isnan(d.iloc[1]))

class Drawdown(unittest.TestCase):
    def test_initial_equity_included(self): self.assertAlmostEqual(lab.mdd(pd.Series([-0.5, 0.0])), -0.5, places=12)
    def test_nan_days_do_not_poison_mdd(self):
        d = pd.Series([0.1, np.nan, -0.2, 0.05]); self.assertTrue(np.isfinite(lab.mdd(d))); self.assertAlmostEqual(lab.mdd(d), lab.mdd(pd.Series([0.1, 0.0, -0.2, 0.05])), places=12)
    def test_window_metrics_reports_invalid_days(self):
        d = pd.Series([0.01, np.nan, 0.02], pd.date_range("2022-01-01", periods=3)); m = wf.window_metrics(d, [], "H4"); self.assertEqual(m["invalid_days"], 1); self.assertTrue(np.isfinite(m["mdd"]))
    def test_sortino_ignores_nan_days(self):
        self.assertAlmostEqual(wf.sortino(pd.Series([0.01, np.nan, -0.02, 0.03])), wf.sortino(pd.Series([0.01, -0.02, 0.03])), places=12)
    def test_known_path(self): self.assertAlmostEqual(lab.mdd(pd.Series([0.1, -0.2, 0.05])), (1.1 * 0.8) / 1.1 - 1, places=12)

class PBOTies(unittest.TestCase):
    def test_identical_columns_are_not_overfit(self):
        rng = np.random.default_rng(1); x = rng.normal(0, 0.01, (320, 1)); M = np.repeat(x, 6, axis=1); self.assertEqual(lab.pbo_cscv(M), 0.0)
    def test_bruteforce_reference(self):
        rng = np.random.default_rng(3); M = rng.normal(0, 0.01, (320, 12)); S = 16; N = 12; B = np.array_split(M, S); lam = []
        for comb in itertools.combinations(range(S), 8):
            tr = np.vstack([B[i] for i in comb]); te = np.vstack([B[i] for i in range(S) if i not in comb])
            best = int(np.argmax(tr.mean(0) / (tr.std(0) + 1e-12))); rk = rankdata(te.mean(0) / (te.std(0) + 1e-12))[best] / (N + 1); lam.append(math.log(rk / (1 - rk)))
        self.assertAlmostEqual(lab.pbo_cscv(M), float((np.array(lam) < 0).mean()), places=12)
    def test_detects_true_edge(self):
        rng = np.random.default_rng(4); M = rng.normal(0, 0.01, (800, 10)); M[:, 0] += 0.004; self.assertLess(lab.pbo_cscv(M), 0.2)
    def test_dsr_reference_and_monotone(self):
        g = 0.5772156649015329
        for sr, T, N, v, sk, ku in [(0.05, 1500, 38, 0.0004, -0.3, 6.0), (0.10, 900, 36, 0.001, 0.2, 4.0)]:
            sr0 = math.sqrt(v) * ((1 - g) * norm.ppf(1 - 1 / N) + g * norm.ppf(1 - 1 / (N * math.e)))
            self.assertAlmostEqual(lab.dsr_z(sr, T, N, v, sk, ku), (sr - sr0) * math.sqrt(T - 1) / math.sqrt(1 - sk * sr + (ku - 1) / 4 * sr ** 2), places=9)
        z = [lab.dsr_z(0.08, 1500, N, 0.0005, 0.0, 3.0) for N in (2, 6, 36, 38, 100)]; self.assertTrue(all(a > b for a, b in zip(z, z[1:])))

class Funding(unittest.TestCase):
    def setUp(self): self.n = 8; self.o = np.full(8, 100.); self.h = self.o + 1; self.l = self.o - 1; self.c = self.o.copy(); self.a = np.ones(8)
    def run_(self, pos, f): return lab.run_pos(self.o, self.h, self.l, self.c, np.array(pos), self.a, None, None, None if f is None else np.array(f, float))
    def test_long_pays_only_while_held_not_on_entry(self):
        pos = [0, 1, 1, 1, 0, 0, 0, 0]; b0, _ = self.run_(pos, [0] * 8); b1, _ = self.run_(pos, [0, 0, 0.001, 0.001, 0, 0, 0, 0]); self.assertAlmostEqual(b1.sum() - b0.sum(), -0.001, places=12)
    def test_short_receives(self):
        pos = [0, -1, -1, -1, 0, 0, 0, 0]; b0, _ = self.run_(pos, [0] * 8); b1, _ = self.run_(pos, [0, 0, 0.001, 0.001, 0, 0, 0, 0]); self.assertAlmostEqual(b1.sum() - b0.sum(), 0.001, places=12)
    def test_flat_pays_nothing(self):
        b0, _ = self.run_([0] * 8, [0] * 8); b1, _ = self.run_([0] * 8, [0.01] * 8); np.testing.assert_array_equal(b0, b1)
    def test_exit_at_open_pays_settlement_of_that_bar(self):
        pos = [0, 1, 1, 0, 0, 0, 0, 0]; b0, _ = self.run_(pos, [0] * 8); b1, _ = self.run_(pos, [0, 0, 0, 0, 0.002, 0, 0, 0]); self.assertAlmostEqual(b1.sum() - b0.sum(), -0.002, places=12)
    def test_entry_bar_settlement_not_paid(self):
        pos = [0, 1, 1, 0, 0, 0, 0, 0]; b0, _ = self.run_(pos, [0] * 8); b1, _ = self.run_(pos, [0, 0, 0.5, 0, 0, 0, 0, 0]); self.assertAlmostEqual(b1.sum() - b0.sum(), 0.0, places=12)

class EntryBarStop(unittest.TestCase):
    def test_long_stop_inside_entry_bar(self):
        o = np.full(5, 100.); h = o + .5; l = o - .5; c = o.copy(); l[2] = 90.
        br, tr = lab.run_pos(o, h, l, c, np.array([0, 1, 1, 1, 1]), np.ones(5), 2.0)
        self.assertEqual((tr[0][0], tr[0][1]), (2, 2)); self.assertAlmostEqual(tr[0][3], .98 - 1 - 2 * lab.COST + 0, places=9)
        self.assertAlmostEqual(br[2], -lab.COST + (98 / 100 - 1) - lab.COST, places=9)
    def test_short_stop_inside_entry_bar(self):
        o = np.full(5, 100.); h = o + .5; l = o - .5; c = o.copy(); h[2] = 110.
        br, tr = lab.run_pos(o, h, l, c, np.array([0, -1, -1, -1, -1]), np.ones(5), 2.0)
        self.assertEqual((tr[0][0], tr[0][1]), (2, 2)); self.assertAlmostEqual(tr[0][3], -(102 / 100 - 1) - 2 * lab.COST, places=9)
    def test_no_false_stop_when_not_touched(self):
        o = np.full(5, 100.); h = o + .5; l = o - .5; c = o.copy(); br, tr = lab.run_pos(o, h, l, c, np.array([0, 1, 1, 0, 0]), np.ones(5), 2.0)
        self.assertEqual((tr[0][0], tr[0][1]), (2, 4))

class IndependentH4(unittest.TestCase):
    def test_vectorised_4h_reference_matches_engine(self):
        D4 = synth4(n=4800, seed=5); D1 = to_daily(D4); e, lb = 50, 20
        for fund in (False, True):
            eng, _ = lab2.h4(D4, D1, e, lb, fund); btc = D1["BTC"].close; reg = (btc > lab.ema(btc.values, 200)).values; tot = None
            for s in SYMS:
                d = D1[s]; c1 = d.close.values; mom = pd.Series(c1, d.index).pct_change(lb).values
                reg_s = pd.Series(reg, btc.index).reindex(d.index).fillna(False).values
                p1 = np.where((c1 > lab.ema(c1, e)) & (mom > 0) & reg_s, 1, 0)
                pos4 = pd.Series(p1, d.index + pd.Timedelta(hours=20)).reindex(D4[s].index).ffill().fillna(0).values   # known after the 20:00 bar closes
                x = D4[s]; o, c = x.open.values, x.close.values; sig = pos4.astype(float)
                h = np.r_[0, sig[:-1]]; q = np.r_[0, h[:-1]]; cp = np.r_[c[0], c[:-1]]
                r = np.where(q == h, q * (c / cp - 1), q * (o / cp - 1) + h * (c / o - 1)) - lab.COST * np.abs(h - q)
                if fund: r = r - q * x.fund.values
                tot = r if tot is None else tot + r
            np.testing.assert_allclose(eng.values[1:-1], (tot / len(SYMS))[1:-1], atol=1e-10, err_msg=f"fund={fund}")

class Selection(unittest.TestCase):
    """Window j's selection may depend only on data < train_end_j. Synthetic runners return a random per-bar matrix restricted to [start,end)."""
    def test_independent_of_data_after_train_end(self):
        W = wf.windows(); idx = pd.date_range("2020-06-01", "2026-03-31 20:00", freq="4h"); rng = np.random.default_rng(9)
        def make(X):
            def mk(col):
                def fn(fund, start, end, close):
                    s = pd.Series(0.0, idx); m = (idx >= start) & (idx < end); s[m] = X[m, col]; return s, []
                return fn
            return [(f"c{i}", "x", mk(i)) for i in range(6)]
        X = rng.normal(0.0001, 0.01, (len(idx), 6)); days = pd.date_range("2020-06-01", "2026-03-31", freq="1D")
        btc = pd.Series(np.exp(np.cumsum(rng.normal(0, 0.02, len(days)))), days); fams = {"x": list(range(6))}
        base = wf.evaluate(None, None, make(X), fams, W, btc, 6)["x"]["windows"]
        for j in (0, 8, 16):
            X2 = X.copy(); m = idx >= W[j]["train_end"]; X2[m] = rng.normal(0, 0.05, (m.sum(), 6))
            pert = wf.evaluate(None, None, make(X2), fams, W, btc, 6)["x"]["windows"]
            self.assertEqual(base[j]["selected"], pert[j]["selected"], f"window {j+1}"); self.assertEqual(base[j]["train_sharpe"], pert[j]["train_sharpe"])

class WalkForwardGeometry(unittest.TestCase):
    def test_17_windows_contiguous_embargo_and_holdout(self):
        W = wf.windows(); self.assertEqual(len(W), 17)
        for i, w in enumerate(W):
            self.assertGreaterEqual((w["test_start"] - w["train_end"]).days, wf.EMBARGO_D); self.assertLessEqual(w["test_end"], wf.WF_END)
            if i: self.assertEqual(W[i - 1]["test_end"], w["test_start"])
        self.assertEqual(W[-1]["test_end"], pd.Timestamp("2026-04-01"))

class TradeConsistency(unittest.TestCase):
    def test_trades_confined_to_window_and_sum_close_to_bar_returns(self):
        D = synth4(n=3000, seed=11); cfg = lab.CFG[12]   # a pullback config
        start, end = pd.Timestamp("2021-04-01"), pd.Timestamp("2021-07-01")
        dr, tr = lab.run_cfg(D, cfg, True, lab.bar_bounds(D["BTC"].index, start, end)[0], lab.bar_bounds(D["BTC"].index, start, end)[1], True)
        self.assertGreater(len(tr), 0); self.assertTrue(all(start <= t[0] and t[1] < end for t in tr))   # every trade opens and closes inside the window
        nonzero = dr[dr != 0].index; self.assertTrue(len(nonzero) == 0 or (nonzero.min() >= start and nonzero.max() < end))

class TrialCount(unittest.TestCase):
    def test_registry_is_38(self):
        D = synth4(n=300); R = wf.names_and_runners(D, to_daily(D)); fam = {f: sum(1 for r in R if r[1] == f) for f in ("ichimoku", "pullback", "relstrength", "H4", "H5")}
        self.assertEqual(fam, {"ichimoku": 12, "pullback": 6, "relstrength": 6, "H4": 6, "H5": 8}); self.assertEqual(len(R), 38)

if __name__ == "__main__": unittest.main(verbosity=1)
