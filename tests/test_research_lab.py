import json, tempfile, unittest
from pathlib import Path
import pandas as pd
from research.lab.preregistration import create_registration, load_registration, load_alternative_market_registration
from research.lab.data import quality_report, fetch_instrument, _parse
from research.lab.alternative_market import SPOT_INSTRUMENTS
from unittest.mock import patch
from research.lab.signals import ichimoku, add_context
from research.lab.backtest import evaluate, evaluate_stateful
from research.lab.cli import _dataset_comparison, _performance_gates

class ResearchLabTests(unittest.TestCase):
 def test_v2_dataset_lock_requires_complete_exact_v1_range_and_market_data_hash(self):
  digest="a"*64
  reference={"start_ms":1000,"end_ms":2000,"market_data_sha256":digest}
  dataset={"start_ms":1000,"end_ms":2000}
  quality={"market_data_sha256":digest}
  self.assertEqual(_dataset_comparison(dataset,quality,reference)["dataset_comparison_status"],"PASS_EXACT_REFERENCE")
  self.assertEqual(_dataset_comparison(dataset,{"market_data_sha256":"different"},reference)["dataset_comparison_status"],"FAIL_REFERENCE_DATA_MISMATCH")
  self.assertEqual(_dataset_comparison({"start_ms":1001,"end_ms":2000},quality,reference)["dataset_comparison_status"],"FAIL_REFERENCE_DATA_MISMATCH")
  self.assertEqual(_dataset_comparison(dataset,quality,{"market_data_sha256":digest})["dataset_comparison_status"],"FAIL_REFERENCE_DATA_MISMATCH")
  self.assertEqual(_dataset_comparison(dataset,quality,{"start_ms":1000,"end_ms":2000,"market_data_sha256":"short"})["dataset_comparison_status"],"FAIL_REFERENCE_DATA_MISMATCH")

 def test_preregistration_is_immutable_and_hash_checked(self):
  with tempfile.TemporaryDirectory() as td:
   p=Path(td)/"pre.json"; doc=create_registration(p)
   self.assertEqual(load_registration(p)["spec_sha256"],doc["spec_sha256"])
   with self.assertRaises(FileExistsError): create_registration(p)
   changed=json.loads(p.read_text()); changed["tunable_parameters"]["rs_lookback_bars"]=167; p.write_text(json.dumps(changed))
   with self.assertRaises(ValueError): load_registration(p)
  with tempfile.TemporaryDirectory() as td:
   p=Path(td)/"pre-v2.json"; v2=create_registration(p,"v2")
   self.assertEqual(v2["registration_id"],"ichimoku-mtf-v2-stateful")
   self.assertEqual(v2["comparison_reference_dataset"]["raw_payload_sha256"],"9aa10dcd0a77d356bfb8a3ac9ff6fc8180a1e48198db6e07399837b938598fbd")
   self.assertIn("Freeze both the raw artifact SHA256",v2["dataset_lock_policy"])
   self.assertEqual(load_registration(p)["spec_sha256"],v2["spec_sha256"])
 def test_innovation5_registration_is_frozen_long_only_spot_comparison(self):
  registration=load_alternative_market_registration("research/evidence/innovation-alternative-market-v1.json")
  self.assertEqual(registration["registration_id"],"innovation-alternative-market-v1")
  self.assertEqual(registration["exposure"]["direction"],"LONG_ONLY")
  self.assertEqual(registration["timeframe"]["base_hours"],4)
  self.assertEqual(registration["source_dataset"]["assets"],__import__("research.lab.preregistration",fromlist=["UNIVERSE"]).UNIVERSE)
  self.assertEqual(len(registration["registration_sha256"]),64)

 def test_v3_preregistration_locks_regime_assumption_and_v2_failure_evidence(self):
  with tempfile.TemporaryDirectory() as td:
   p=Path(td)/"pre-v3.json"; v3=create_registration(p,"v3")
   self.assertEqual(v3["registration_id"],"ichimoku-mtf-v3-btc-regime")
   self.assertEqual(v3["diagnosis_of_v2_failure"]["source_workflow_run_id"],46405721184)
   self.assertEqual(v3["diagnosis_of_v2_failure"]["source_artifact_id"],15372381210)
   self.assertEqual(v3["diagnosis_of_v2_failure"]["evidence"]["ichimoku_mtf_stateful"]["profit_factor"],0.9492853496454562)
   self.assertEqual(v3["regime_filter"]["reference_asset"],"BTC-USDT-SWAP")
   self.assertEqual(v3["regime_filter"]["parameters_added"],0)
   self.assertEqual(load_registration(p)["spec_sha256"],v3["spec_sha256"])

 def test_spot_mapping_is_exactly_the_frozen_nine_and_parser_uses_spot_units(self):
  from research.lab.preregistration import UNIVERSE
  self.assertEqual(set(SPOT_INSTRUMENTS),set(UNIVERSE))
  self.assertEqual(SPOT_INSTRUMENTS["BTC-USDT-SWAP"],"BTC-USDT")
  row=["0","100","101","99","100.5","2","200","200","1"]
  parsed=_parse([row],"BTC-USDT","SPOT")[0]
  self.assertEqual(parsed["market_type"],"SPOT")
  self.assertIsNone(parsed["volume_contracts"])
  self.assertEqual(parsed["volume_base"],2.0)
  self.assertEqual(parsed["volume_quote_currency"],200.0)
  self.assertEqual(parsed["volume_quote_usdt"],200.0)

 def test_quality_gate_fails_closed_on_per_asset_fetch_error(self):
  from research.lab.preregistration import UNIVERSE
  rows=[]
  for i in range(24*100):
   px=100+i*.01; rows.append({"timestamp_ms":i*3600000,"open":px,"high":px+1,"low":px-1,"close":px+.1,"volume_quote_usdt":1000,"confirmed":True})
  doc={"classification":"RESEARCH_ONLY","provider":"OKX_PUBLIC_SPOT_MARKET_DATA","market_type":"SPOT","bar":"1H","start_ms":0,"end_ms":24*100*3600000,"retrieved_at_utc":"2026-11-30T00:00:00Z","instruments":{s:[dict(x) for x in rows] for s in UNIVERSE},"fetch_errors":{"BNB-USDT-SWAP":"instrument_not_available"}}
  self.assertEqual(quality_report(doc,now_ms=doc["end_ms"])["status"],"DEGRADED")
  self.assertIn("BNB-USDT-SWAP",quality_report(doc,now_ms=doc["end_ms"])["fetch_errors"])

 def test_okx_history_fetch_uses_documented_maximum_page_size(self):
  candle=["0","100","101","99","100.5","10","10","1005","1"]
  with patch("research.lab.data._get",side_effect=[{"data":[]},{"data":[candle]}]) as mock_get:
   rows=fetch_instrument("BTC-USDT-SWAP",0,3600000)
  self.assertEqual(len(rows),1)
  self.assertEqual(mock_get.call_args_list[0].args[0],"/api/v5/market/candles")
  self.assertEqual(mock_get.call_args_list[0].args[1]["limit"],"300")
  self.assertEqual(mock_get.call_args_list[1].args[0],"/api/v5/market/history-candles")
  self.assertEqual(mock_get.call_args_list[1].args[1]["limit"],"100")

 def test_quality_requires_all_nine_assets_and_rejects_duplicates(self):
  rows=[]
  for i in range(24*100):
   px=100+i*.01; rows.append({"timestamp_ms":i*3600000,"open":px,"high":px+1,"low":px-1,"close":px+.1,"volume_quote_usdt":1000,"confirmed":True})
  symbols=["BTC-USDT-SWAP","ETH-USDT-SWAP","SOL-USDT-SWAP","BNB-USDT-SWAP","XRP-USDT-SWAP","DOGE-USDT-SWAP","ADA-USDT-SWAP","LINK-USDT-SWAP","AVAX-USDT-SWAP"]
  doc={"classification":"RESEARCH_ONLY","provider":"OKX_PUBLIC_MARKET_DATA","bar":"1H","start_ms":0,"end_ms":24*100*3600000,"retrieved_at_utc":"2026-11-30T00:00:00Z","instruments":{s:[dict(x) for x in rows] for s in symbols}}
  first_quality=quality_report(doc,now_ms=doc["end_ms"])
  self.assertEqual(first_quality["status"],"PASS")
  changed_retrieval=dict(doc); changed_retrieval["retrieved_at_utc"]="2026-11-30T01:00:00Z"
  second_quality=quality_report(changed_retrieval,now_ms=doc["end_ms"])
  self.assertEqual(first_quality["market_data_sha256"],second_quality["market_data_sha256"])
  self.assertNotEqual(first_quality["raw_payload_sha256"],second_quality["raw_payload_sha256"])
  doc["instruments"]["BTC-USDT-SWAP"].append(dict(rows[-1]))
  self.assertEqual(quality_report(doc,now_ms=doc["end_ms"])["status"],"DEGRADED")
  wrong=dict(doc); wrong["instruments"]=dict(doc["instruments"])
  wrong["instruments"]["FAKE-USDT-SWAP"]=wrong["instruments"].pop("AVAX-USDT-SWAP")
  wrong["instruments"]["BTC-USDT-SWAP"]=list(rows)
  self.assertEqual(quality_report(wrong,now_ms=wrong["end_ms"])["status"],"DEGRADED")
 def test_ichimoku_cloud_uses_only_lagged_values(self):
  n=200; close=pd.Series(range(100,100+n),dtype=float)
  frame=pd.DataFrame({"timestamp_ms":[i*3600000 for i in range(n)],"open":close,"high":close+1,"low":close-1,"close":close,"volume_quote_usdt":1000})
  out=ichimoku(frame)
  self.assertAlmostEqual(out.senkou_a_visible.iloc[80],(out.tenkan.iloc[54]+out.kijun.iloc[54])/2)
 def test_mtf_context_is_only_available_after_completed_higher_timeframe_bar(self):
  n=24*110
  close=pd.Series([100.0+i*0.01 for i in range(n)])
  frame=pd.DataFrame({"timestamp_ms":[i*3600000 for i in range(n)],"open":close,"high":close+1,"low":close-1,"close":close,"volume_quote_usdt":1000.0})
  result=add_context({"BTC-USDT-SWAP":frame})["BTC-USDT-SWAP"]
  # At the 03:00 candle close, the 4H bar ending 04:00 is not yet available.
  # The 04:00 close is the first point where that completed 4H candle may be used.
  self.assertEqual(result.loc[2,"timestamp_ms"],2*3600000)
  self.assertEqual(result.loc[3,"timestamp_ms"],3*3600000)
  self.assertTrue(pd.isna(result.loc[2,"mtf_4h_context_close_time"]))
  self.assertEqual(result.loc[3,"mtf_4h_context_close_time"],pd.Timestamp("1970-01-01T04:00:00Z"))
  self.assertIn("ichimoku_mtf_state",result.columns)
  self.assertIn("donchian_state",result.columns)
  self.assertEqual(result["volume_entry_gate"].dtype,bool)
 def test_backtest_uses_walk_forward_oos_and_explicit_costs(self):
  n=24*31*8
  start=pd.Timestamp("2024-01-01T00:00:00Z").value//1_000_000
  ts=[start+i*3600000 for i in range(n)]
  signal=[1 if i%2==0 else -1 for i in range(n)]
  close=[101.0 if i%2==0 else 99.0 for i in range(n)]
  d=pd.DataFrame({"timestamp_ms":ts,"open":[100.0]*n,"high":[102.0]*n,"low":[98.0]*n,"close":close,"signal":signal,"atr14":[1.0]*n})
  result=evaluate({"BTC-USDT-SWAP":d})
  self.assertEqual(result["classification"],"RESEARCH_ONLY")
  self.assertGreater(result["trade_count"],0)
  self.assertGreater(len(result["walk_forward_folds"]),0)
  self.assertFalse(result["parameter_tuning_on_test"])
  self.assertEqual(len(result["walk_forward_folds"]),1)
  self.assertTrue(result["walk_forward_folds"][0]["test_window_complete"])
  data_end_exclusive=pd.to_datetime(ts[-1],unit="ms",utc=True)+pd.Timedelta(hours=1)
  self.assertLessEqual(pd.Timestamp(result["walk_forward_folds"][0]["test_end"]),data_end_exclusive)
  self.assertEqual(result["funding_status"],"UNAVAILABLE_NOT_INCLUDED")
  self.assertEqual(result["dsr_status"],"UNAVAILABLE_NOT_COMPUTED")
  self.assertEqual(result["pbo_status"],"UNAVAILABLE_NOT_COMPUTED")
  self.assertEqual(result["brier_status"],"UNAVAILABLE_NOT_CALIBRATED")
  self.assertEqual(result["costs"]["round_trip_pct"],0.12)
  self.assertEqual(result["risk_model"]["nominal_reward_risk"],1.5)
  self.assertTrue(result["complete_hourly_grid"])
  self.assertIn(result["sharpe_status"],["COMPUTED_COMPLETE_HOURLY_GRID","UNDEFINED_ZERO_VARIANCE"])
  self.assertEqual(result["dsr_status"],"UNAVAILABLE_NOT_COMPUTED")
  self.assertEqual(result["pbo_status"],"UNAVAILABLE_NOT_COMPUTED")
  self.assertEqual(result["brier_score"],"UNAVAILABLE_NOT_CALIBRATED")
 def test_sharpe_is_not_reported_as_annualized_when_hourly_grid_has_gaps(self):
  n=24*31*8
  start=pd.Timestamp("2024-01-01T00:00:00Z").value//1_000_000
  ts=[start+i*3600000 for i in range(n)]
  signal=[1 if i%2==0 else -1 for i in range(n)]
  close=[101.0 if i%2==0 else 99.0 for i in range(n)]
  d=pd.DataFrame({"timestamp_ms":ts,"open":[100.0]*n,"high":[102.0]*n,"low":[98.0]*n,"close":close,"signal":signal,"atr14":[1.0]*n})
  d=d.drop(index=[24*30*7+5]).reset_index(drop=True)
  result=evaluate({"BTC-USDT-SWAP":d})
  self.assertFalse(result["complete_hourly_grid"])
  self.assertIsNone(result["sharpe"])
  self.assertEqual(result["sharpe_status"],"UNAVAILABLE_INCOMPLETE_HOURLY_GRID")

 def test_ichimoku_exposes_persistent_trend_state_separately_from_breakout(self):
  n=220
  close=pd.Series([100.0+i*0.2 for i in range(n)])
  frame=pd.DataFrame({"timestamp_ms":[i*3600000 for i in range(n)],"open":close,"high":close+1,"low":close-1,"close":close,"volume_quote_usdt":1000.0})
  out=ichimoku(frame)
  self.assertTrue(bool(out.ichi_bull_state.iloc[-1]))
  self.assertGreater(int(out.ichi_bull_state.sum()),int(out.ichi_long.sum()))
 def test_cross_sectional_relative_strength_has_no_future_bar_dependency(self):
  n=190
  ts=[i*3600000 for i in range(n)]
  a=pd.Series([100.0+i*0.5 for i in range(n)])
  b=pd.Series([100.0+i*0.1 for i in range(n)])
  def frame(close):
   return pd.DataFrame({"timestamp_ms":ts,"open":close,"high":close+1,"low":close-1,"close":close,"volume_quote_usdt":1000.0})
  baseline=add_context({"BTC-USDT-SWAP":frame(a),"ETH-USDT-SWAP":frame(b)})
  changed=b.copy()
  changed.iloc[171:]=changed.iloc[171:]*4.0
  mutated=add_context({"BTC-USDT-SWAP":frame(a),"ETH-USDT-SWAP":frame(changed)})
  # Row 170's decision uses the close of that candle, not any later candle.
  self.assertEqual(
   baseline["BTC-USDT-SWAP"].loc[170,"cross_sectional_rs_rank"],
   mutated["BTC-USDT-SWAP"].loc[170,"cross_sectional_rs_rank"],
  )


 def test_v3_btc_regime_filter_is_closed_bar_and_future_independent(self):
  n=220
  ts=[i*3600000 for i in range(n)]
  btc_close=pd.Series([100.0+i*0.2 for i in range(n)])
  eth_close=pd.Series([100.0+i*0.1 for i in range(n)])
  def frame(close):
   return pd.DataFrame({"timestamp_ms":ts,"open":close,"high":close+1,"low":close-1,"close":close,"volume_quote_usdt":1000.0})
  baseline=add_context({"BTC-USDT-SWAP":frame(btc_close),"ETH-USDT-SWAP":frame(eth_close)})
  mutated_btc=btc_close.copy()
  mutated_btc.iloc[171:]=mutated_btc.iloc[171:]*0.25
  mutated=add_context({"BTC-USDT-SWAP":frame(mutated_btc),"ETH-USDT-SWAP":frame(eth_close)})
  self.assertIn("ichimoku_mtf_regime_state",baseline["ETH-USDT-SWAP"].columns)
  self.assertEqual(
   baseline["ETH-USDT-SWAP"].loc[170,"btc_regime"],
   mutated["ETH-USDT-SWAP"].loc[170,"btc_regime"],
  )
  self.assertEqual(
   baseline["ETH-USDT-SWAP"].loc[170,"ichimoku_mtf_regime_state"],
   mutated["ETH-USDT-SWAP"].loc[170,"ichimoku_mtf_regime_state"],
  )

 def test_stateful_backtest_holds_until_state_exit_and_respects_walk_forward(self):
  n=24*31*8
  start=pd.Timestamp("2024-01-01T00:00:00Z").value//1_000_000
  ts=[start+i*3600000 for i in range(n)]
  times=pd.to_datetime(ts,unit="ms",utc=True)
  first_test=next(i for i,t in enumerate(times) if t>=times[0]+pd.DateOffset(months=6))
  state=[0]*n
  state[first_test+10:first_test+15]=[1]*5
  close=[100.0+i*0.02 for i in range(n)]
  frame=pd.DataFrame({
   "timestamp_ms":ts,"open":[x-0.01 for x in close],"high":[x+0.5 for x in close],
   "low":[x-0.5 for x in close],"close":close,"atr14":[1.0]*n,
   "state":state,"gate":[True]*n,
  })
  result=evaluate_stateful({"BTC-USDT-SWAP":frame},"state",risk_config={"stop_atr_multiple":1.5,"target_atr_multiple":2.25})
  self.assertGreater(result["trade_count"],0)
  self.assertTrue(result["complete_hourly_grid"])
  self.assertGreater(result["trades"][0]["holding_hours"],1.0)
  self.assertEqual(result["trades"][0]["exit_reason"],"STATE_EXIT_AT_OPEN")
  self.assertFalse(result["parameter_tuning_on_test"])
 def test_stateful_overlapping_walk_forward_uses_unique_latest_fold_ownership(self):
  index=pd.date_range("2024-01-01T00:00:00Z","2024-10-01T00:00:00Z",freq="h",inclusive="left")
  n=len(index)
  ts=(index.astype("int64")//1_000_000).astype("int64").tolist()
  first_test=next(i for i,t in enumerate(index) if t>=index[0]+pd.DateOffset(months=6))
  close=[100.0+i*0.001 for i in range(n)]
  state=[0]*n
  state[first_test-1:]=[1]*(n-first_test+1)
  frame=pd.DataFrame({
   "timestamp_ms":ts,"open":[x-0.0005 for x in close],
   "high":[x+0.2 for x in close],"low":[x-0.2 for x in close],
   "close":close,"atr14":[1.0]*n,"state":state,
  })
  result=evaluate_stateful({"BTC-USDT-SWAP":frame},"state")
  self.assertEqual(len(result["walk_forward_folds"]),2)
  folds=result["walk_forward_folds"]
  self.assertEqual(folds[0]["oos_ownership_policy"],"LATEST_FOLD_WINS_UNIQUE_INTERVAL")
  self.assertEqual(folds[0]["scored_oos_end"],folds[1]["scored_oos_start"])
  self.assertEqual(
   sum(f["scored_unique_oos_rows"] for f in folds),
   result["oos_timestamp_count"],
  )
  self.assertEqual(result["trade_count"],2)
  self.assertTrue(all(t["exit_reason"]=="OOS_OWNERSHIP_WINDOW_END" for t in result["trades"]))
  self.assertEqual(result["walk_forward_method"].count("LATEST_FOLD_WINS"),1)

 def test_true_buy_hold_ignores_atr_brackets_and_holds_to_test_window_end(self):
  n=24*31*8
  start=pd.Timestamp("2024-01-01T00:00:00Z").value//1_000_000
  ts=[start+i*3600000 for i in range(n)]
  close=[100.0+i*0.01 for i in range(n)]
  frame=pd.DataFrame({
   "timestamp_ms":ts,"open":[x-0.005 for x in close],
   "high":[x+5.0 for x in close],"low":[x-5.0 for x in close],
   "close":close,"atr14":[1.0]*n,"buy_hold_signal":[1]*n,
  })
  result=evaluate_stateful(
   {"BTC-USDT-SWAP":frame},"buy_hold_signal",
   hold_to_test_end=True,
  )
  self.assertGreater(result["trade_count"],0)
  self.assertTrue(all(t["exit_reason"]=="TEST_WINDOW_END" for t in result["trades"]))
  self.assertGreater(min(t["holding_hours"] for t in result["trades"]),600.0)
  self.assertEqual(result["risk_model"]["mode"],"UNBRACKETED_BUY_AND_HOLD_TEST_WINDOW")
  self.assertEqual(
   result["execution_model"],
   "BUY_AND_HOLD_NEXT_BAR_OPEN_TO_TEST_WINDOW_END_NO_STOPS_NO_STATE_EXIT",
  )

 def test_stateful_portfolio_sharpe_requires_all_registered_assets_each_hour(self):
  n=24*31*8
  start=pd.Timestamp("2024-01-01T00:00:00Z").value//1_000_000
  ts=[start+i*3600000 for i in range(n)]
  times=pd.to_datetime(ts,unit="ms",utc=True)
  first_test=next(i for i,t in enumerate(times) if t>=times[0]+pd.DateOffset(months=6))
  state=[0]*n
  state[first_test+10:first_test+30]=[1]*20
  close=[100.0+i*0.01 for i in range(n)]
  def make_frame():
   return pd.DataFrame({
    "timestamp_ms":ts,"open":[x-0.005 for x in close],"high":[x+0.5 for x in close],
    "low":[x-0.5 for x in close],"close":close,"atr14":[1.0]*n,"state":state,
   })
  btc=make_frame()
  eth=make_frame().drop(index=first_test+20).reset_index(drop=True)
  result=evaluate_stateful(
   {"BTC-USDT-SWAP":btc,"ETH-USDT-SWAP":eth},
   "state",
   risk_config={"stop_atr_multiple":1.5,"target_atr_multiple":2.25},
  )
  self.assertFalse(result["complete_hourly_grid"])
  self.assertIsNone(result["sharpe"])
  self.assertEqual(result["sharpe_status"],"UNAVAILABLE_INCOMPLETE_HOURLY_GRID")
  self.assertLess(result["oos_common_timestamp_coverage_pct"],100.0)
  self.assertEqual(len(result["walk_forward_folds"]),1)
  self.assertTrue(result["walk_forward_folds"][0]["test_window_complete"])
  data_end_exclusive=times[-1]+pd.Timedelta(hours=1)
  self.assertLessEqual(pd.Timestamp(result["walk_forward_folds"][0]["test_end"]),data_end_exclusive)

 def test_stateful_volume_entry_gate_can_block_entries(self):
  n=24*31*8
  start=pd.Timestamp("2024-01-01T00:00:00Z").value//1_000_000
  ts=[start+i*3600000 for i in range(n)]
  times=pd.to_datetime(ts,unit="ms",utc=True)
  first_test=next(i for i,t in enumerate(times) if t>=times[0]+pd.DateOffset(months=6))
  state=[0]*n
  state[first_test+10:first_test+30]=[1]*20
  close=[100.0+i*0.01 for i in range(n)]
  frame=pd.DataFrame({
   "timestamp_ms":ts,"open":[x-0.005 for x in close],"high":[x+0.5 for x in close],
   "low":[x-0.5 for x in close],"close":close,"atr14":[1.0]*n,
   "state":state,"gate":[False]*n,
  })
  result=evaluate_stateful({"BTC-USDT-SWAP":frame},"state",entry_gate_col="gate")
  self.assertEqual(result["trade_count"],0)
  self.assertEqual(result["status"],"NO_TRADES")

 def test_performance_gate_never_passes_when_pbo_is_unavailable(self):
  registration={"registration_id":"ichimoku-mtf-v2-stateful","validation":{"minimum_trade_count_for_performance_gate":100,"performance_gate":{"profit_factor_min":1.2,"max_drawdown_max":0.25}}}
  good_core={"trade_count":150,"profit_factor":1.35,"mean_net_return":0.001,"max_drawdown":-0.18,"pbo_status":"UNAVAILABLE_NOT_COMPUTED"}
  result=_performance_gates(registration,{"STRATEGY":good_core})["STRATEGY"]
  self.assertTrue(result["core_metrics_pass"])
  self.assertEqual(result["status"],"UNAVAILABLE_PBO")
  failed={**good_core,"profit_factor":0.9}
  self.assertEqual(_performance_gates(registration,{"STRATEGY":failed})["STRATEGY"]["status"],"FAIL_CORE")

 def test_v3_comparative_gate_requires_improvement_and_calibration_evidence(self):
  registration={"registration_id":"ichimoku-mtf-v3-btc-regime","validation":{"minimum_trade_count_for_performance_gate":100,"performance_gate":{"profit_factor_min":1.2,"max_drawdown_max":0.25}}}
  v3={"trade_count":150,"profit_factor":1.4,"mean_net_return":0.002,"max_drawdown":-0.2,"pbo_status":"UNAVAILABLE_NOT_COMPUTED"}
  v2={"trade_count":200,"profit_factor":1.1,"mean_net_return":0.001,"max_drawdown":-0.22,"pbo_status":"UNAVAILABLE_NOT_COMPUTED"}
  result=_performance_gates(registration,{"ICHIMOKU_MTF_BTC_REGIME_RESTRICTED":v3,"ICHIMOKU_MTF_STATEFUL_V2_REFERENCE":v2})["V3_VS_V2_COMPARATIVE_GATE"]
  self.assertTrue(result["core_metrics_pass"])
  self.assertEqual(result["status"],"UNAVAILABLE_PBO")
  v3_bad={**v3,"profit_factor":1.0}
  result=_performance_gates(registration,{"ICHIMOKU_MTF_BTC_REGIME_RESTRICTED":v3_bad,"ICHIMOKU_MTF_STATEFUL_V2_REFERENCE":v2})["V3_VS_V2_COMPARATIVE_GATE"]
  self.assertEqual(result["status"],"FAIL_CORE")

if __name__=="__main__": unittest.main()
