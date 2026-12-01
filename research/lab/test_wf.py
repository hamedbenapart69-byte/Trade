"""FIXTURE tests: walk-forward window integrity (no leakage / no overlap) and funding accounting in the engine (synthetic arrays)."""
import sys, unittest, numpy as np, pandas as pd
sys.path.insert(0,__file__.rsplit("/",1)[0]); import wf, lab
class T(unittest.TestCase):
    def test_windows_no_leakage(self):
        w=wf.windows(); self.assertEqual(len(w),17)
        for x in w:
            self.assertLess(x["train_end"],x["test_start"]); self.assertEqual((x["test_start"]-x["train_end"]).days,wf.EMBARGO_D)
            self.assertLessEqual(x["test_end"],wf.WF_END)
        for a,b in zip(w,w[1:]): self.assertEqual(a["test_end"],b["test_start"])   # contiguous, non-overlapping test windows
    def test_holdout_after_all_tests(self): self.assertTrue(all(x["test_end"]<=wf.HOLDOUT_START for x in wf.windows()))
    def test_funding_not_charged_on_entry_bar(self):
        o=np.full(5,100.); h=o+1; l=o-1; c=o.copy(); pos=np.array([0,1,1,1,0])
        fund=np.array([0.0,0.001,0.0,0.0,0.0])
        br,_=lab.run_pos(o,h,l,c,pos,np.ones(5),None,None,fund)
        b0,_=lab.run_pos(o,h,l,c,pos,np.ones(5),None)
        self.assertAlmostEqual(br.sum()-b0.sum(),0.0,places=9)
    def test_drawdown_includes_initial_capital(self):
        self.assertAlmostEqual(lab.mdd(pd.Series([-0.10,0.0])), -0.10, places=9)
    def test_window_starts_flat_without_carrying_prior_position(self):
        o=np.full(7,100.); h=o+1; l=o-1; c=o.copy()
        pos=np.array([0,1,1,1,0,0,0])
        br,tr=lab.run_pos(o,h,l,c,pos,np.ones(7),None,start_idx=3,end_idx=6)
        self.assertEqual(len(tr),1)
        self.assertEqual(tr[0][0],3)
        self.assertAlmostEqual(br[3],-lab.COST,places=9)
    def test_funding_at_exit_open_is_charged_before_exit(self):
        o=np.full(5,100.); h=o+1; l=o-1; c=o.copy()
        pos=np.array([0,1,1,0,0])
        fund=np.array([0.0,0.0,0.0,0.0,0.001])
        br,_=lab.run_pos(o,h,l,c,pos,np.ones(5),None,None,fund)
        b0,_=lab.run_pos(o,h,l,c,pos,np.ones(5),None)
        self.assertAlmostEqual(br.sum()-b0.sum(),-0.001,places=9)
    def test_pbo_exact_ties_are_not_counted_as_below_median(self):
        M=np.ones((160,4),dtype=float)
        self.assertEqual(lab.pbo_cscv(M),0.0)
    def test_intraday_returns_are_compounded_not_summed(self):
        idx=pd.date_range("2024-01-01",periods=6,freq="4h")
        daily=wf.daily_compound(pd.Series([0.10,0.10,0.0,0.0,0.0,0.0],index=idx))
        self.assertAlmostEqual(float(daily.iloc[0]),0.21,places=9)
    def test_nonfinite_trade_returns_are_disclosed_and_excluded(self):
        t=[(pd.Timestamp("2024-01-01"),pd.Timestamp("2024-01-02"),1,0.1),
           (pd.Timestamp("2024-01-02"),pd.Timestamp("2024-01-03"),1,float("nan"))]
        m=wf.trade_metrics(t)
        self.assertEqual(m["raw_trade_count"],2)
        self.assertEqual(m["invalid_trades"],1)
        self.assertEqual(m["n"],1)
        self.assertAlmostEqual(m["exp"],0.1,places=9)
    def test_funding_charged_long(self):
        o=np.full(6,100.); h=o+1; l=o-1; c=o.copy(); pos=np.array([0,1,1,1,0,0]); f=np.full(6,0.001)
        br,tr=lab.run_pos(o,h,l,c,pos,np.ones(6),None,None,f); b0,t0=lab.run_pos(o,h,l,c,pos,np.ones(6),None)
        self.assertAlmostEqual(br.sum()-b0.sum(),-3*0.001,places=9); self.assertAlmostEqual(tr[0][3]-t0[0][3],-3*0.001,places=9)
    def test_funding_received_short(self):
        o=np.full(5,100.); h=o+1; l=o-1; c=o.copy(); pos=np.array([0,-1,-1,0,0]); f=np.full(5,0.001)
        br,_=lab.run_pos(o,h,l,c,pos,np.ones(5),None,None,f); b0,_=lab.run_pos(o,h,l,c,pos,np.ones(5),None); self.assertAlmostEqual(br.sum()-b0.sum(),2*0.001,places=9)
if __name__=="__main__": unittest.main()
