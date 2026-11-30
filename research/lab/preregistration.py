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

def canonical_bytes(value: dict) -> bytes:
 return json.dumps(value,sort_keys=True,separators=(",",":"),ensure_ascii=False).encode()
def digest(value: dict) -> str: return hashlib.sha256(canonical_bytes(value)).hexdigest()
def create_registration(path: str|Path) -> dict:
 p=Path(path)
 if p.exists(): raise FileExistsError(f"pre_registration_already_exists:{p}")
 doc=dict(SPEC); doc["registered_at_utc"]=datetime.now(timezone.utc).isoformat(); doc["spec_sha256"]=digest(doc)
 p.parent.mkdir(parents=True,exist_ok=True); p.write_text(json.dumps(doc,indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
 return doc
def load_registration(path: str|Path) -> dict:
 doc=json.loads(Path(path).read_text(encoding="utf-8")); expected=doc.pop("spec_sha256",None)
 if not expected or digest(doc)!=expected: raise ValueError("pre_registration_hash_mismatch")
 if doc.get("classification")!="RESEARCH_ONLY": raise ValueError("research_classification_missing")
 if doc.get("universe")!=UNIVERSE: raise ValueError("research_universe_mismatch")
 doc["spec_sha256"]=expected
 return doc
