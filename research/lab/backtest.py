"""Next-bar one-bar-hold research backtest; explicit proxy limitations and costs."""
from __future__ import annotations
import numpy as np, pandas as pd
ROUND_TRIP_COST=0.0012

def evaluate(frames: dict[str,pd.DataFrame]) -> dict:
 trades=[]
 for symbol,frame in frames.items():
  d=frame.sort_values("timestamp_ms").copy()
  d["entered_signal"]=d.signal.shift(1).fillna(0).astype(int)
  d["gross_return"]=d.entered_signal*(d.close/d.open-1.0)
  d["net_return"]=d.gross_return-ROUND_TRIP_COST*(d.entered_signal!=0)
  for r in d[d.entered_signal!=0].itertuples():
   trades.append({"symbol":symbol,"timestamp_ms":int(r.timestamp_ms),"direction":"LONG" if r.entered_signal>0 else "SHORT","gross_return":float(r.gross_return),"net_return":float(r.net_return)})
 if not trades:
  return {"status":"NO_TRADES","trade_count":0,"win_rate":None,"profit_factor":None,"mean_net_return":None,"max_drawdown":None,"sharpe":None,"classification":"RESEARCH_ONLY"}
 t=pd.DataFrame(trades).sort_values("timestamp_ms"); returns=t.net_return.to_numpy(float)
 wins=returns[returns>0]; losses=-returns[returns<0]
 pf=float(wins.sum()/losses.sum()) if losses.sum()>0 else None
 equity=np.cumprod(1.0+returns); peak=np.maximum.accumulate(equity); dd=equity/peak-1.0
 sd=float(np.std(returns,ddof=1)) if len(returns)>1 else 0.0
 sharpe=float(np.mean(returns)/sd*np.sqrt(24*365)) if sd>0 else None
 return {"status":"COMPUTED","classification":"RESEARCH_ONLY","trade_count":int(len(t)),"win_rate":float(np.mean(returns>0)),"profit_factor":pf,"mean_net_return":float(np.mean(returns)),"max_drawdown":float(np.min(dd)),"sharpe_trade_frequency_proxy":sharpe,"costs":{"fee_pct_per_side":0.04,"slippage_pct_per_side":0.02,"round_trip_pct":0.12},"funding_status":"UNAVAILABLE_NOT_INCLUDED","execution_model":"NEXT_BAR_OPEN_TO_SAME_BAR_CLOSE_ONE_BAR_HOLD_PROXY","trades":trades,"limitations":["No funding deducted; this is not fully net of perpetual carry.","No bid/ask or market-impact replay; slippage is a fixed conservative proxy.","Sharpe is a trade-frequency proxy, not a portfolio-time-series Sharpe.","Single-venue OHLCV; RESEARCH_ONLY, not production evidence."]}
