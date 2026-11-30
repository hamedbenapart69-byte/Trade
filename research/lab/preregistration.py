"""Immutable pre-run research registration with deterministic content hashing."""
from __future__ import annotations
import hashlib, json
from pathlib import Path
from datetime import datetime, timezone

UNIVERSE = ["BTC-USDT-SWAP","ETH-USDT-SWAP","SOL-USDT-SWAP","BNB-USDT-SWAP","XRP-USDT-SWAP","DOGE-USDT-SWAP","ADA-USDT-SWAP","LINK-USDT-SWAP","AVAX-USDT-SWAP"]
SPEC = {
 "schema_version":"1.0.0","classification":"RESEARCH_ONLY","registration_id":"ichimoku-mtf-v1",
 "universe":UNIVERSE,"primary_timeframe":"1H","confirmation_timeframes":["4H","1D"],
 "hypotheses":[
  {"id":"H1","statement":"Ichimoku trend alignment across 1H/4H/1D has positive net expectancy after declared transaction costs.","falsification":"OOS net expectancy <= 0 or profit factor < 1.0."},
  {"id":"H2","statement":"Cross-sectional 7-day relative strength adds ranking information beyond the single-asset trend state.","falsification":"OOS rank correlation with forward returns <= 0."},
  {"id":"H3","statement":"A volume expansion filter reduces low-quality breakouts without eliminating all opportunities.","falsification":"Filtered OOS expectancy is not greater than unfiltered expectancy."}],
 "fixed_indicator_constants":{"tenkan":9,"kijun":26,"senkou_b":52,"atr_period":14,"stop_atr_multiple":1.5,"target_atr_multiple":2.25},
 "tunable_parameters":{"rs_lookback_bars":168,"volume_lookback":20,"volume_ratio_min":1.2},
 "timestamp_semantics":{"source_candle_timestamp":"OPEN","feature_decision_timestamp":"CLOSE","higher_timeframe_context":"AVAILABLE_ONLY_AFTER_COMPLETE_4H_OR_1D_BAR_CLOSE"},
 "execution":{"entry":"next_bar_open","exit":"ATR stop 1.5x / target 2.25x; otherwise same_bar_close; maximum one-bar hold","position_sizing":"1x_notional_no_leverage","fee_pct_per_side":0.04,"slippage_pct_per_side":0.02,"round_trip_cost_pct":0.12,"funding":"UNAVAILABLE_NOT_INCLUDED","data_scope":"OKX_PUBLIC_USDT_PERPETUAL_OHLCV"},
 "validation":{"walk_forward":"6m_train_2m_test_1m_step","minimum_coverage_pct":95.0,"no_parameter_tuning_on_test":True},
 "metrics":["trade_count","win_rate","profit_factor","mean_net_return","max_drawdown","sharpe","brier_status"],
 "limitations":["Single-venue OHLCV research only; no market-wide provider federation claim.","Funding is not included until real funding history is separately fetched and quality-validated.","Results are RESEARCH_ONLY and cannot satisfy Stage 2 or any production acceptance gate."]}



# V2 is created only after the immutable V1 artifact demonstrated a real failure.
# Indicator parameters are unchanged; V2 changes the signal/holding assumptions.
SPEC_V2 = json.loads(json.dumps(SPEC))
SPEC_V2.update({
 "registration_id":"ichimoku-mtf-v2-stateful",
 "version":"v2",
 "diagnosis_of_v1_failure":{
  "source_workflow_run_id":46374974086,
  "source_artifact_id":15355634732,
  "diagnosis_codes":["D2_ASSUMPTION","D3_IMPLEMENTATION","D4_THRESHOLD"],
  "evidence":{
   "ichimoku_mtf":{"oos_trades":1,"win_rate":0.0,"profit_factor":0.0,"mean_net_return":-0.0060476454},
   "ichimoku_mtf_volume_filter":{"oos_trades":0},
   "cross_sectional_rs":{"oos_trades":65880,"win_rate":0.4120,"profit_factor":0.7624,"mean_net_return":-0.0006451},
   "ema_50_200_baseline":{"oos_trades":118584,"win_rate":0.3819,"profit_factor":0.5941,"mean_net_return":-0.0012068},
   "donchian_20_baseline":{"oos_trades":10416,"win_rate":0.3805,"profit_factor":0.7233,"mean_net_return":-0.0010300},
   "buy_hold_baseline":{"oos_trades":118584,"win_rate":0.3828,"profit_factor":0.5803,"mean_net_return":-0.0012597,"diagnosis":"hourly_long_entries_not_true_buy_and_hold"}
  },
  "why_v1_failed":"V1 required simultaneous 1H/4H/1D breakout events and forced every strategy into a one-bar hold. The 4H/1D crossover-event confirmation yielded only one OOS Ichimoku trade; the volume filter yielded none. Persistent EMA/RS states were repeatedly re-entered each hour, and the so-called Buy & Hold baseline was actually a repeated one-hour long entry. These are signal/holding-assumption and implementation defects, not parameter-tuning opportunities."
 },
 "hypotheses":[
  {"id":"H1","statement":"Persistent 1H/4H/1D Ichimoku trend alignment with stateful holding produces an adequately sampled OOS strategy with positive net expectancy after costs.","falsification":"OOS trade count < 100 or profit factor <= 1.0 or mean net return <= 0."},
  {"id":"H2","statement":"A volume expansion entry gate improves stateful MTF profit factor without eliminating all trades.","falsification":"The volume-gated strategy has zero OOS trades or its profit factor is no higher than the ungated stateful MTF strategy."},
  {"id":"H3","statement":"Stateful EMA, Donchian and cross-sectional RS baselines plus a true Buy & Hold baseline provide horizon-consistent comparisons.","falsification":"Baseline state transitions, holding periods or Buy & Hold lifecycle fail deterministic tests."}
 ],
 "execution":{
  "entry":"next_bar_open_after_previous_closed_bar_state",
  "exit":"hold_until_state_neutral_or_opposite; ATR stop 1.5x / target 2.25x; gap-aware fills; stop-first if both levels touch; force close at each OOS test-window end",
  "position_sizing":"fixed_1_over_9_notional_per_asset_slot; cash_when_no_signal; no leverage",
  "fee_pct_per_side":0.04,
  "slippage_pct_per_side":0.02,
  "round_trip_cost_pct":0.12,
  "funding":"UNAVAILABLE_NOT_INCLUDED",
  "data_scope":"LOCKED_OKX_PUBLIC_USDT_PERPETUAL_OHLCV"
 },
 "comparison_reference_dataset":{
  "source_workflow_run_id":46374974086,
  "source_artifact_id":15355634732,
  "raw_payload_sha256":"9aa10dcd0a77d356bfb8a3ac9ff6fc8180a1e48198db6e07399837b938598fbd",
  "market_data_sha256":"c2cfaa9282069345f561d02d6041c5583394e8dc1da32969b0fbd1d22b1740a5",
  "start_ms":1732950000000,
  "end_ms":1796022000000,
  "bars_per_asset":17520,
  "assets":9,
  "timeframe":"1H"
 },
 "dataset_lock_policy":"Freeze both the raw artifact SHA256 and a market-data content SHA256 immediately after fetching and quality validation, before any strategy evaluation. The market-data content hash excludes retrieval timestamp metadata and covers provider, bar, start/end and all nine instrument candles. Use the exact V1 start_ms/end_ms and report whether the content hash matches V1. Do not silently substitute data.",
 "validation":{
  "walk_forward":"6m_train_2m_test_1m_step",
  "minimum_coverage_pct":95.0,
  "require_complete_hourly_oos_grid_for_sharpe":True,
  "overlapping_test_timestamps":"LATEST_FOLD_WINS",
  "no_parameter_tuning_on_test":True,
  "minimum_trade_count_for_performance_gate":100,
  "performance_gate":{"profit_factor_min":1.2,"max_drawdown_max":0.25,"pbo_max":0.5}
 },
 "metrics":["trade_count","win_rate","profit_factor","mean_net_return","mean_holding_hours","max_drawdown","sharpe","brier_status","dsr_status","pbo_status"],
 "limitations":[
  "V2 is a RESEARCH_ONLY diagnostic version; it cannot promote Stage 2 or enable production signals.",
  "Funding is unavailable and is not included in PnL.",
  "No bid/ask replay or market-impact model; slippage remains a fixed proxy.",
  "DSR, PBO and Brier remain UNAVAILABLE until their independent implementations and evidence exist.",
  "The source dataset is locked to the exact V1 raw payload hash; no refreshed data is mixed into this comparison."
 ]
})

def canonical_bytes(value: dict) -> bytes:
 return json.dumps(value,sort_keys=True,separators=(",",":"),ensure_ascii=False).encode()
def digest(value: dict) -> str: return hashlib.sha256(canonical_bytes(value)).hexdigest()
def create_registration(path: str|Path, version: str="v1") -> dict:
 p=Path(path)
 if p.exists(): raise FileExistsError(f"pre_registration_already_exists:{p}")
 if version not in {"v1","v2"}: raise ValueError("unsupported_research_registration_version")
 spec=SPEC if version=="v1" else SPEC_V2
 doc=json.loads(json.dumps(spec)); doc["registered_at_utc"]=datetime.now(timezone.utc).isoformat(); doc["spec_sha256"]=digest(doc)
 p.parent.mkdir(parents=True,exist_ok=True); p.write_text(json.dumps(doc,indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
 return doc
def load_registration(path: str|Path) -> dict:
 doc=json.loads(Path(path).read_text(encoding="utf-8")); expected=doc.pop("spec_sha256",None)
 if not expected or digest(doc)!=expected: raise ValueError("pre_registration_hash_mismatch")
 if doc.get("classification")!="RESEARCH_ONLY": raise ValueError("research_classification_missing")
 if doc.get("registration_id") not in {"ichimoku-mtf-v1","ichimoku-mtf-v2-stateful"}: raise ValueError("unknown_research_registration_id")
 if doc.get("universe")!=UNIVERSE: raise ValueError("research_universe_mismatch")
 doc["spec_sha256"]=expected
 return doc
