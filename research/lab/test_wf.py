"""FIXTURE tests: walk-forward window integrity (no leakage / no overlap) and funding accounting in the engine (synthetic arrays)."""
import sys, unittest, numpy as np, pandas as pd
sys.path.insert(0,__file__.rsplit("/",1)[0]); import wf, lab, lab2, ingest_vision
class T(unittest.TestCase):
    def test_windows_no_leakage(self):
        w=wf.windows(); self.assertEqual(len(w),15)
        for x in w:
            self.assertLess(x["train_end"],x["test_start"]); self.assertEqual((x["test_start"]-x["train_end"]).days,wf.EMBARGO_D)
            self.assertLessEqual(x["test_end"],wf.WF_END)
        for a,b in zip(w,w[1:]): self.assertEqual(a["test_end"],b["test_start"])   # contiguous, non-overlapping test windows
    def test_holdout_after_all_tests(self):
        w=wf.windows()
        self.assertTrue(all(x["test_end"]<=wf.KNOWN_CONTAMINATION_START for x in w))
        self.assertEqual(w[-1]["test_end"],wf.WF_END)
        self.assertTrue(all(x["train_end"]<wf.KNOWN_CONTAMINATION_START for x in w))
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

    def test_daily_compound_preserves_incomplete_day_as_missing(self):
        idx=pd.date_range("2024-01-01",periods=6,freq="4h")
        bars=pd.Series([0.10,0.10,np.nan,0.0,0.0,0.0],index=idx)
        daily=wf.daily_compound(bars)
        self.assertTrue(np.isnan(daily.iloc[0]))

    def test_performance_replay_requires_explicit_cost_basis(self):
        self.assertIsNone(wf.resolve_cost_basis(None))
        self.assertAlmostEqual(wf.resolve_cost_basis("A")["per_side"],0.0006)
        self.assertAlmostEqual(wf.resolve_cost_basis("B")["per_side"],0.0003)
        self.assertAlmostEqual(wf.resolve_cost_basis("C")["per_side"],0.0005)
        self.assertIsNone(wf.resolve_cost_basis("UNSPECIFIED"))

    def test_relative_strength_trade_records_keep_symbol_identity(self):
        idx=pd.date_range("2024-01-01",periods=200,freq="4h")
        D={}
        for j,sym in enumerate(lab.SYMS):
            close=100.0*np.power(1.0+0.001*(j+1),np.arange(len(idx)))
            D[sym]=pd.DataFrame({"open":close*0.999,"high":close*1.002,
                "low":close*0.998,"close":close,"volume":np.ones(len(idx)),
                "taker_buy_base":np.ones(len(idx)),"fund":np.zeros(len(idx))},index=idx)
        _,trades=lab.run_cfg(D,("relstrength",(14,2),None,None),False,1,None,True)
        self.assertGreater(len(trades),0)
        self.assertTrue(all(len(t)==5 for t in trades))
        self.assertTrue(all(t[4] in lab.SYMS for t in trades))

    def test_trade_ledger_distinguishes_unverified_and_nonfinite_pnl(self):
        rel=wf.trade_ledger_record(1,"rel","relstrength",
            (pd.Timestamp("2024-01-01"),pd.Timestamp("2024-01-02"),1,0.05,"BTC"))
        bad=wf.trade_ledger_record(2,"h5","H5",
            (pd.Timestamp("2024-01-01"),pd.Timestamp("2024-01-02"),1,float("nan"),"ETH"))
        good=wf.trade_ledger_record(3,"h5","H5",
            (pd.Timestamp("2024-01-01"),pd.Timestamp("2024-01-02"),-1,0.02,"SOL"))
        self.assertIsNone(rel["net_return"])
        self.assertEqual(rel["return_status"],"NOT_VERIFIED_WEIGHTED_LEG_PNL")
        self.assertIsNone(bad["net_return"])
        self.assertEqual(bad["return_status"],"NOT_VERIFIED_NONFINITE_TRADE_RETURN")
        self.assertAlmostEqual(good["net_return"],0.02)
        self.assertEqual(good["return_status"],"VERIFIED_ENGINE_TRADE_RETURN")

    def test_persisted_evidence_has_stable_hashes_and_symbol_trade_ledger(self):
        import json, tempfile
        idx=pd.date_range("2024-01-01",periods=3,freq="D")
        fixed=pd.DataFrame({0:[0.01,np.nan,-0.02]},index=idx)
        runners=[("cfg0","H5",None)]
        trades=[{"config_id":0,"config_name":"cfg0","family":"H5",
            "entry_time":"2024-01-01T00:00:00","exit_time":"2024-01-02T00:00:00",
            "side":1,"net_return":0.01,"symbol":"BTC"}]
        with tempfile.TemporaryDirectory() as tmp:
            manifest=wf.persist_fixed_evidence(fixed,trades,runners,tmp,"A")
            self.assertEqual(manifest["config_count"],1)
            self.assertEqual(manifest["missing_cells"],1)
            self.assertEqual(manifest["trade_ledger_records"],1)
            self.assertEqual(manifest["trade_ledger_missing_symbol_records"],0)
            self.assertEqual(len(manifest["matrix_sha256"]),64)
            self.assertEqual(len(manifest["trade_ledger_sha256"]),64)
            with open(f"{tmp}/fixed_config_trade_ledger.jsonl",encoding="utf-8") as h:
                row=json.loads(h.readline())
            self.assertEqual(row["symbol"],"BTC")
            self.assertEqual(row["config_name"],"cfg0")

    def test_pbo_rejects_nonfinite_return_matrix(self):
        M=np.ones((32,4),dtype=float); M[3,1]=np.nan
        with self.assertRaises(ValueError): lab.pbo_cscv(M)

    def test_window_metrics_reports_missing_coverage(self):
        d=pd.Series([0.01,np.nan,-0.01],index=pd.date_range("2024-01-01",periods=3))
        m=wf.window_metrics(d,[],"ichimoku")
        self.assertEqual(m["days"],3)
        self.assertEqual(m["valid_days"],2)
        self.assertEqual(m["missing_days"],1)
        self.assertAlmostEqual(m["coverage_ratio"],2/3)
        self.assertEqual(m["path_status"],"INCOMPLETE_DATA")

    def test_missing_funding_archive_is_not_zero_funding(self):
        k=pd.DataFrame({"open_time":[1577836800000,1577851200000,1580515200000]})
        f=pd.DataFrame({"calc_time":[1577836800000],"rate":[0.001]})
        out,coverage=ingest_vision.attach_funding(k,f,{"2020-01"})
        self.assertAlmostEqual(float(out["fund"].iloc[0]),0.001)
        self.assertAlmostEqual(float(out["fund"].iloc[1]),0.0)
        self.assertTrue(np.isnan(out["fund"].iloc[2]))
        self.assertEqual(coverage["funding_unavailable_bars"],1)

    def test_funding_interval_anomaly_is_not_zero_funding(self):
        k=pd.DataFrame({"open_time":[1577836800000,1577851200000,1577865600000]})
        f=pd.DataFrame({"calc_time":[1577836800000,1577865600000],"rate":[0.001,0.001]})
        out,coverage=ingest_vision.attach_funding(
            k,f,{"2020-01"},[(1577836800000,1577865600000)],[])
        self.assertAlmostEqual(float(out["fund"].iloc[0]),0.001)
        self.assertTrue(np.isnan(out["fund"].iloc[1]))
        self.assertTrue(np.isnan(out["fund"].iloc[2]))
        self.assertEqual(coverage["funding_interval_anomaly_bars"],2)

    def test_weighted_funding_missing_rate_is_unavailable(self):
        value=lab.weighted_funding_cashflow(np.array([0.5,-0.5]),np.array([0.001,np.nan]))
        self.assertTrue(np.isnan(value))
        self.assertAlmostEqual(lab.weighted_funding_cashflow(np.array([0.5,0.0]),np.array([0.001,np.nan])),0.0005)

    def test_causal_indicators_are_prefix_invariant_under_truncation(self):
        n=500; cut=420; x=np.arange(n,dtype=float)
        close=100.0+0.015*x+2.0*np.sin(x/11.0)
        df=pd.DataFrame({"open":close,"high":close+0.6+0.1*np.sin(x/7.0),
            "low":close-0.6-0.1*np.cos(x/9.0),"close":close,
            "volume":np.ones(n),"taker_buy_base":np.ones(n),
            "fund":np.zeros(n)},index=pd.date_range("2023-01-01",periods=n,freq="4h"))
        short=df.iloc[:cut]
        np.testing.assert_array_equal(
            lab.sig_ichimoku(df,(9,26,52,1,2.5))[:cut],
            lab.sig_ichimoku(short,(9,26,52,1,2.5)))
        np.testing.assert_array_equal(
            lab.sig_pullback(df,(40,3.0))[:cut],
            lab.sig_pullback(short,(40,3.0)))
        np.testing.assert_array_equal(
            lab2.h5_signal(df,20,1)[:cut],
            lab2.h5_signal(short,20,1))

    def test_h5_does_not_zero_fill_a_missing_asset_bar(self):
        idx=pd.date_range("2024-01-01",periods=8,freq="4h")
        D={}
        for sym in lab.SYMS:
            use_idx=idx.delete(3) if sym=="XRP" else idx
            base=np.arange(len(use_idx),dtype=float)+100.0
            D[sym]=pd.DataFrame({
                "open":base,"high":base+1,"low":base-1,"close":base+0.2,
                "volume":np.ones(len(use_idx)),"taker_buy_base":np.ones(len(use_idx)),
                "fund":np.zeros(len(use_idx))
            },index=use_idx)
        portfolio,_=lab2.h5(D,2,2.0,0,False)
        self.assertTrue(np.isnan(portfolio.loc[idx[3]]))

if __name__=="__main__": unittest.main()
