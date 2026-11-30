"""CLI for immutable preregistration, OKX data acquisition, quality and research run."""
from __future__ import annotations
import argparse,json
from datetime import datetime,timezone
from pathlib import Path
import pandas as pd
from .preregistration import create_registration,load_registration,UNIVERSE
from .data import fetch_universe,quality_report,save_dataset,load_dataset
from .signals import add_context
from .backtest import evaluate

def main() -> int:
 p=argparse.ArgumentParser(description="CFSS RESEARCH_ONLY lab; no production signal promotion")
 sub=p.add_subparsers(dest="command",required=True)
 pre=sub.add_parser("preregister"); pre.add_argument("--output",default="research/evidence/preregistration-ichimoku-v1.json")
 fetch=sub.add_parser("fetch"); fetch.add_argument("--days",type=int,default=730); fetch.add_argument("--output",default="research/data/okx-nine-asset-1h.json")
 run=sub.add_parser("run"); run.add_argument("--data",default="research/data/okx-nine-asset-1h.json"); run.add_argument("--registration",default="research/evidence/preregistration-ichimoku-v1.json"); run.add_argument("--output",default="research/evidence/ichimoku-v1-report.json")
 args=p.parse_args()
 if args.command=="preregister":
  doc=create_registration(args.output); print(json.dumps({"status":"REGISTERED","classification":"RESEARCH_ONLY","spec_sha256":doc["spec_sha256"]})); return 0
 if args.command=="fetch":
  now_ms=int(datetime.now(timezone.utc).timestamp()*1000)
  end=(now_ms//3_600_000)*3_600_000
  start=end-args.days*24*60*60*1000
  dataset=fetch_universe(start,end,UNIVERSE); quality=quality_report(dataset); save_dataset(dataset,args.output)
  print(json.dumps({"data_path":args.output,"quality":quality},indent=2)); return 0 if quality["status"]=="PASS" else 2
 registration=load_registration(args.registration); dataset=load_dataset(args.data); quality=quality_report(dataset)
 if quality["status"]!="PASS": raise SystemExit("research_data_quality_gate_failed")
 frames={k:pd.DataFrame(v) for k,v in dataset["instruments"].items()}
 parameters=registration["tunable_parameters"]; constants=registration["fixed_indicator_constants"]
 risk_config={"stop_atr_multiple":constants["stop_atr_multiple"],"target_atr_multiple":constants["target_atr_multiple"]}
 features=add_context(frames,parameters,constants)
 strategies={"ICHIMOKU_MTF":evaluate(features,"signal",risk_config),"ICHIMOKU_MTF_VOLUME_FILTER":evaluate(features,"ichimoku_mtf_volume_signal",risk_config),"CROSS_SECTIONAL_RS":evaluate(features,"rs_rank_signal",risk_config),"EMA_50_200_BASELINE":evaluate(features,"ema_cross_signal",risk_config),"DONCHIAN_20_BASELINE":evaluate(features,"donchian_signal",risk_config),"BUY_AND_HOLD_BASELINE":evaluate(features,"buy_hold_signal",risk_config)}
 report={"classification":"RESEARCH_ONLY","registration_sha256":registration["spec_sha256"],"dataset_quality":quality,"strategies":strategies,"generated_at_utc":datetime.now(timezone.utc).isoformat(),"promotion_status":"NOT_ELIGIBLE_STAGE2_UNCHANGED"}
 out=Path(args.output); out.parent.mkdir(parents=True,exist_ok=True); out.write_text(json.dumps(report,indent=2,allow_nan=False)+"\n",encoding="utf-8")
 print(json.dumps(report,indent=2,allow_nan=False)); return 0
if __name__=="__main__": raise SystemExit(main())
