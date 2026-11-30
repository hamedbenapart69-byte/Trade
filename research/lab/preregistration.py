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
  "The V2 comparison is locked to the exact V1 start/end range and market-data content SHA256; the raw artifact SHA256 is retained for provenance but differs when retrieval metadata changes."
 ]
})


# V3 is preregistered only after V2 failed its OOS expectancy/PF gate.
# V3 changes the regime assumption, not the Ichimoku or ATR parameters.
SPEC_V3 = json.loads(json.dumps(SPEC_V2))
SPEC_V3.update({
 "registration_id":"ichimoku-mtf-v3-btc-regime",
 "version":"v3",
 "diagnosis_of_v2_failure":{
  "source_workflow_run_id":46381825323,
  "source_artifact_id":15359945851,
  "diagnosis_codes":["D2_ASSUMPTION","D5_REGIME","D4_THRESHOLD"],
  "evidence":{
   "ichimoku_mtf_stateful":{"oos_trades":1859,"win_rate":0.3910704679935449,"profit_factor":0.9360288464226652,"mean_net_return":-0.0005452974023443896,"max_drawdown":-0.21323844697515393,"sharpe":-0.3980057508964349},
   "ichimoku_mtf_volume_gate":{"oos_trades":1410,"win_rate":0.3943262411347518,"profit_factor":0.8882370394362414,"mean_net_return":-0.0010248803610196499,"max_drawdown":-0.22253939221046393,"sharpe":-0.7391639934001829},
   "cross_sectional_rs":{"profit_factor":0.7655190491229861,"max_drawdown":-0.577454729559902},
   "ema_50_200":{"profit_factor":0.7757160916807848,"max_drawdown":-0.3157393643439774},
   "donchian_20":{"profit_factor":0.8642726908723821,"max_drawdown":-0.5298401867001166},
   "buy_and_hold":{"profit_factor":0.7775803936979662,"max_drawdown":-0.7102599855281986},
   "walk_forward":{"folds":17,"ichimoku_pf_below_1_in_folds":11,"ichimoku_positive_mean_return_folds":7},
   "data_quality":{"status":"PASS","assets":9,"bars_per_asset":17520,"coverage_pct":100.0},
   "dataset_comparison":{"status":"PASS_EXACT_REFERENCE","market_data_sha256":"c2cfaa9282069345f561d02d6041c5583394e8dc1da32969b0fbd1d22b1740a5"}
  },
  "why_v2_failed":"The stateful MTF trend model produced 1,859 OOS trades but PF 0.936 and negative mean net return (-0.0545%/trade), below the preregistered PF >=1.2 gate. The volume entry gate was worse (PF 0.888). The unfiltered Ichimoku model had PF below 1.0 in 11 of 17 overlapping walk-forward test folds, with only 7 folds showing positive mean trade return. DSR, PBO and Brier remain unavailable; funding was not included. The observed variation is consistent with regime sensitivity, but does not prove a causal regime effect."
 },
 "hypotheses":[
  {"id":"H1","statement":"Restricting persistent 1H/4H/1D Ichimoku positions to the direction of the contemporaneously closed BTC 1H EMA50/EMA200 regime improves net OOS expectancy and PF versus the identical unfiltered V2 state.","falsification":"V3 PF <= V2 PF, V3 mean net return <= 0, or fewer than 100 OOS trades."},
  {"id":"H2","statement":"The BTC regime filter reduces adverse trend exposure without breaching the 25% max drawdown threshold.","falsification":"V3 max drawdown exceeds 25% or regime alignment does not reduce adverse exposure."},
  {"id":"H3","statement":"The BTC regime feature is timestamp-safe and uses only fully closed BTC hourly bars.","falsification":"Any signal at timestamp t changes when BTC candles after t are mutated, or any unclosed candle is used."}
 ],
 "regime_filter":{
  "reference_asset":"BTC-USDT-SWAP",
  "regime_definition":"BULL when closed BTC EMA50 > EMA200; BEAR when closed BTC EMA50 < EMA200; otherwise TRANSITION",
  "long_permission":"asset Ichimoku MTF state is bullish AND BTC regime is BULL",
  "short_permission":"asset Ichimoku MTF state is bearish AND BTC regime is BEAR",
  "transition_permission":"NO_POSITION",
  "timestamp_rule":"BTC EMA state is computed on closed 1H candles and forward-filled only from the actual close timestamp",
  "parameters_added":0
 },
 "validation":{
  "walk_forward":"6m_train_2m_test_1m_step",
  "minimum_coverage_pct":95.0,
  "require_complete_hourly_oos_grid_for_sharpe":True,
  "overlapping_test_timestamps":"LATEST_FOLD_WINS",
  "no_parameter_tuning_on_test":True,
  "minimum_trade_count_for_performance_gate":100,
  "performance_gate":{"profit_factor_min":1.2,"max_drawdown_max":0.25,"pbo_max":0.5},
  "comparative_gate":{"v3_profit_factor_must_exceed_v2":True,"mean_net_return_must_be_positive":True}
 },
 "metrics":["trade_count","win_rate","profit_factor","mean_net_return","mean_holding_hours","max_drawdown","sharpe","brier_status","dsr_status","pbo_status"],
 "limitations":[
  "V3 remains RESEARCH_ONLY and cannot promote Stage 2 or production signals.",
  "Funding remains UNAVAILABLE_NOT_INCLUDED.",
  "No bid/ask replay or market-impact replay; slippage is a fixed proxy.",
  "DSR, PBO and Brier remain UNAVAILABLE; no performance gate may pass by omission.",
  "BTC regime filter is a preregistered hypothesis, not a proven edge.",
  "Single venue, nine fixed assets; results are not evidence of production provider independence."
 ]
})

SPEC_INNOVATION5 = {
 "schema_version":"1.0.0",
 "classification":"RESEARCH_ONLY",
 "registration_id":"innovation-alternative-market-v1",
 "protocol":"INNOVATION_PROTOCOL_5_ALTERNATIVE_MARKET",
 "universe":UNIVERSE,
 "source_market":{
  "venue":"OKX",
  "market_type":"SPOT",
  "provider":"OKX_PUBLIC_SPOT_MARKET_DATA",
  "bar":"1H",
  "instrument_mapping":{
   "BTC-USDT-SWAP":"BTC-USDT","ETH-USDT-SWAP":"ETH-USDT","SOL-USDT-SWAP":"SOL-USDT",
   "BNB-USDT-SWAP":"BNB-USDT","XRP-USDT-SWAP":"XRP-USDT","DOGE-USDT-SWAP":"DOGE-USDT",
   "ADA-USDT-SWAP":"ADA-USDT","LINK-USDT-SWAP":"LINK-USDT","AVAX-USDT-SWAP":"AVAX-USDT"
  }
 },
 "comparison_market":{
  "venue":"OKX","market_type":"USDT_PERPETUAL","provider":"OKX_PUBLIC_MARKET_DATA",
  "source_workflow_run_id":46374974086,"source_artifact_id":15355634732,
  "start_ms":1732950000000,"end_ms":1796022000000,
  "market_data_sha256":"c2cfaa9282069345f561d02d6041c5583394e8dc1da32969b0fbd1d22b1740a5"
 },
 "strategy":{
  "hypothesis":"The identical fixed 4H Ichimoku MTF strategy with fully closed 1D context retains positive OOS expectancy on the same nine assets in spot markets.",
  "base_timeframe_hours":4,"higher_context_hours":24,
  "ichimoku_constants":{"tenkan":9,"kijun":26,"senkou_b":52},
  "risk_constants":{"atr_period":14,"stop_atr_multiple":1.5,"target_atr_multiple":2.25},
  "tunable_parameters_added":0,
  "entry":"next 4H bar open after prior fully closed 4H and 1D states confirm",
  "exit":"neutral/opposite state, ATR stop/target, or forced test-window close",
  "same_bar_stop_and_target":"STOP_FIRST_CONSERVATIVE",
  "portfolio":"fixed 1/9 notional per asset slot; unused slots remain cash; no leverage"
 },
 "costs":{"fee_pct_per_side":0.04,"slippage_pct_per_side":0.02,"round_trip_pct":0.12,"classification":"FIXED_COMPARABILITY_PROXY_NOT_VERIFIED_SPOT_FEE_TIER"},
 "validation":{
  "walk_forward":"6m_context_2m_test_1m_step",
  "overlapping_test_timestamps":"LATEST_FOLD_WINS",
  "minimum_oos_trades":100,"profit_factor_min":1.2,
  "mean_net_return_min_exclusive":0,"max_drawdown_abs_max":0.25,"pbo_max":0.5,
  "no_parameter_tuning_on_test":True,
  "higher_timeframe_context":"ONLY_AFTER_COMPLETE_1D_CLOSE"
 },
 "reference_perpetual_metrics":{
  "source_workflow_run_id":46387238001,"source_artifact_id":15361261486,
  "trade_count":995,"win_rate":0.4050,"profit_factor":1.1457,
  "mean_net_return":0.002225,"max_drawdown":-0.2385,"sharpe":0.6802
 },
 "hypotheses":[
  {"id":"H1","statement":"The unchanged 4H MTF plus 1D context strategy produces positive OOS net expectancy and PF >= 1.2 on the exact nine-asset spot universe.","falsification":"Spot PF < 1.2, mean net return <= 0, fewer than 100 OOS trades, MaxDD > 25%, or PBO unavailable."},
  {"id":"H2","statement":"The strategy's apparent 4H perpetual behavior is not solely an artifact of the perpetual market type.","falsification":"Spot and perpetual results diverge materially or spot has no positive net expectancy; report market-type dependence without changing parameters."},
  {"id":"H3","statement":"Spot volume units, symbol mapping, and closed 4H/1D feature timestamps are represented without conflating spot and perpetual contracts.","falsification":"Any spot volume is labelled as contracts, any asset mapping is missing/ambiguous, or future higher-timeframe data affects a prior signal."}
 ],
 "scope_boundary":{
  "same_venue_different_market_type":True,
  "independent_exchange_claim":False,
  "production_provider_qualification":False,
  "futures_signal_promotion":False,
  "stage2_promotion":False
 },
 "limitations":[
  "This is an OKX spot reference, not a second independent exchange venue.",
  "Spot results cannot qualify a futures strategy for production.",
  "Funding is not applicable to spot and is not included in either comparison result.",
  "The 0.12% round-trip cost is a fixed comparability proxy, not a verified spot fee tier.",
  "DSR, PBO and Brier remain UNAVAILABLE until independently implemented and validated; no gate may pass by omission.",
  "All outputs remain RESEARCH_ONLY and cannot change Stage 2 or production admission."
 ]
}


def create_innovation5_registration(path: str|Path) -> dict:
 p=Path(path)
 if p.exists(): raise FileExistsError(f"pre_registration_already_exists:{p}")
 doc=json.loads(json.dumps(SPEC_INNOVATION5))
 doc["registered_at_utc"]=datetime.now(timezone.utc).isoformat()
 doc["spec_sha256"]=digest(doc)
 p.parent.mkdir(parents=True,exist_ok=True)
 p.write_text(json.dumps(doc,indent=2,ensure_ascii=False)+"\\n",encoding="utf-8")
 return doc

def canonical_bytes(value: dict) -> bytes:
 return json.dumps(value,sort_keys=True,separators=(",",":"),ensure_ascii=False).encode()
def digest(value: dict) -> str: return hashlib.sha256(canonical_bytes(value)).hexdigest()
def create_registration(path: str|Path, version: str="v1") -> dict:
 p=Path(path)
 if p.exists(): raise FileExistsError(f"pre_registration_already_exists:{p}")
 if version not in {"v1","v2","v3"}: raise ValueError("unsupported_research_registration_version")
 spec=SPEC if version=="v1" else (SPEC_V2 if version=="v2" else SPEC_V3)
 doc=json.loads(json.dumps(spec)); doc["registered_at_utc"]=datetime.now(timezone.utc).isoformat(); doc["spec_sha256"]=digest(doc)
 p.parent.mkdir(parents=True,exist_ok=True); p.write_text(json.dumps(doc,indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
 return doc
def load_registration(path: str|Path) -> dict:
 doc=json.loads(Path(path).read_text(encoding="utf-8")); expected=doc.pop("spec_sha256",None)
 if not expected or digest(doc)!=expected: raise ValueError("pre_registration_hash_mismatch")
 if doc.get("classification")!="RESEARCH_ONLY": raise ValueError("research_classification_missing")
 if doc.get("registration_id") not in {"ichimoku-mtf-v1","ichimoku-mtf-v2-stateful","ichimoku-mtf-v3-btc-regime","innovation-alternative-market-v1"}: raise ValueError("unknown_research_registration_id")
 if doc.get("universe")!=UNIVERSE: raise ValueError("research_universe_mismatch")
 doc["spec_sha256"]=expected
 return doc
