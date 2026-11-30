"""Fixed-rule walk-forward backtest with next-bar open fills and explicit limitations."""
from __future__ import annotations
import numpy as np, pandas as pd
ROUND_TRIP_COST=0.0012

def evaluate(frames: dict[str,pd.DataFrame], signal_col: str="signal") -> dict:
 all_parts=[]
 for symbol,frame in frames.items():
  d=frame.sort_values("timestamp_ms").copy()
  if signal_col not in d: continue
  d["entered_signal"]=d[signal_col].shift(1).fillna(0).astype(int)
  d["gross_return"]=d.entered_signal*(d.close/d.open-1.0)
  d["net_return"]=d.gross_return-ROUND_TRIP_COST*(d.entered_signal!=0)
  d["symbol"]=symbol
  all_parts.append(d[["timestamp_ms","symbol","entered_signal","gross_return","net_return"]])
 if not all_parts:
  return {"status":"UNAVAILABLE","classification":"RESEARCH_ONLY","reason":"no_strategy_frames"}
 all_data=pd.concat(all_parts,ignore_index=True).sort_values(["timestamp_ms","symbol"])
 start=pd.to_datetime(int(all_data.timestamp_ms.min()),unit="ms",utc=True)
 end=pd.to_datetime(int(all_data.timestamp_ms.max()),unit="ms",utc=True)
 test_start=start+pd.DateOffset(months=6); fold_index=0; oos_parts=[]; folds=[]
 while test_start<end:
  test_end=test_start+pd.DateOffset(months=2)
  test=all_data[(pd.to_datetime(all_data.timestamp_ms,unit="ms",utc=True)>=test_start)&(pd.to_datetime(all_data.timestamp_ms,unit="ms",utc=True)<test_end)].copy()
  if not test.empty:
   test["fold_index"]=fold_index; oos_parts.append(test)
   folds.append({"fold":fold_index,"train_context_start":start.isoformat(),"train_context_end":test_start.isoformat(),"test_start":test_start.isoformat(),"test_end":test_end.isoformat(),"test_rows":int(len(test)),"parameter_fitting":"NONE_FIXED_PREREGISTERED_RULE"})
  fold_index+=1; test_start=test_start+pd.DateOffset(months=1)
 if not oos_parts:
  return {"status":"UNAVAILABLE","classification":"RESEARCH_ONLY","reason":"no_walk_forward_test_windows","available_start":start.isoformat(),"available_end":end.isoformat()}
 oos=pd.concat(oos_parts,ignore_index=True).sort_values(["timestamp_ms","symbol","fold_index"]).drop_duplicates(["timestamp_ms","symbol"],keep="last")
 trades=oos[oos.entered_signal!=0].copy()
 if trades.empty:
  return {"status":"NO_TRADES","classification":"RESEARCH_ONLY","trade_count":0,"walk_forward_folds":folds,"funding_status":"UNAVAILABLE_NOT_INCLUDED"}
 r=trades.net_return.to_numpy(float); wins=r[r>0]; losses=-r[r<0]
 pf=float(wins.sum()/losses.sum()) if losses.sum()>0 else None
 # Equal-weight portfolio across active instruments at each timestamp; cash when no position.
 hourly=trades.groupby("timestamp_ms").net_return.mean().sort_index()
 equity=(1.0+hourly).cumprod(); drawdown=equity/equity.cummax()-1.0
 sd=float(hourly.std(ddof=1)) if len(hourly)>1 else 0.0
 sharpe=float(hourly.mean()/sd*np.sqrt(24*365)) if sd>0 else None
 return {"status":"COMPUTED","classification":"RESEARCH_ONLY","trade_count":int(len(trades)),"win_rate":float(np.mean(r>0)),"profit_factor":pf,"mean_net_return":float(np.mean(r)),"max_drawdown":float(drawdown.min()),"sharpe_hourly_equal_weight_proxy":sharpe,"oos_timestamp_count":int(len(hourly)),"walk_forward_folds":folds,"walk_forward_method":"6m historical context / 2m test / 1m step; fixed preregistered rules; overlapping test predictions deduplicated by symbol/timestamp retaining latest fold","parameter_tuning_on_test":False,"costs":{"fee_pct_per_side":0.04,"slippage_pct_per_side":0.02,"round_trip_pct":0.12},"funding_status":"UNAVAILABLE_NOT_INCLUDED","execution_model":"NEXT_BAR_OPEN_TO_SAME_BAR_CLOSE_ONE_BAR_HOLD_PROXY","trades":trades[["timestamp_ms","symbol","entered_signal","gross_return","net_return","fold_index"]].to_dict(orient="records"),"limitations":["No funding deducted; this is not fully net of perpetual carry.","No bid/ask or market-impact replay; slippage is a fixed conservative proxy.","One-bar holding is a research execution proxy, not a production order-fill model.","Sharpe is an equal-weight hourly portfolio proxy; no margin, liquidation or leverage simulation.","Single-venue OHLCV; RESEARCH_ONLY, not production evidence."]}
