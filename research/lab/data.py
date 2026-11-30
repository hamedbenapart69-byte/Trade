"""OKX public OHLCV acquisition and fail-closed candle quality checks."""
from __future__ import annotations
import json, time, urllib.parse, urllib.request, hashlib
from datetime import datetime, timezone
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import threading
from .preregistration import UNIVERSE

BASE="https://www.okx.com"
BAR_MS=3_600_000
HISTORY_PAGE_LIMIT=300  # OKX documented maximum for /market/history-candles
USER_AGENT="CFSS-Research-Lab/1.0 (public market data; read-only)"
_REQUEST_INTERVAL_SECONDS=0.12
_REQUEST_LOCK=threading.Lock()
_NEXT_REQUEST_START=0.0

def _throttle_request_start() -> None:
 global _NEXT_REQUEST_START
 with _REQUEST_LOCK:
  now=time.monotonic()
  scheduled=max(now,_NEXT_REQUEST_START)
  _NEXT_REQUEST_START=scheduled+_REQUEST_INTERVAL_SECONDS
  delay=scheduled-now
 if delay>0:
  time.sleep(delay)

def _get(path: str, params: dict[str,str], timeout: int=20) -> dict:
 url=BASE+path+"?"+urllib.parse.urlencode(params)
 req=urllib.request.Request(url,headers={"User-Agent":USER_AGENT,"Accept":"application/json"})
 _throttle_request_start()
 with urllib.request.urlopen(req,timeout=timeout) as response:
  if response.status!=200: raise RuntimeError(f"okx_http_status:{response.status}")
  payload=json.loads(response.read().decode("utf-8"))
 if payload.get("code")!="0": raise RuntimeError("okx_api_error:"+str(payload.get("code"))+":"+str(payload.get("msg")))
 return payload

def _parse(rows: list[list[str]], inst_id: str, market_type: str = "SWAP") -> list[dict]:
 out=[]
 for r in rows:
  if len(r)<9: continue
  try:
   if market_type == "SPOT":
    row={"timestamp_ms":int(r[0]),"open":float(r[1]),"high":float(r[2]),"low":float(r[3]),"close":float(r[4]),"volume_contracts":None,"volume_base":float(r[5]),"volume_quote_currency":float(r[6]),"volume_quote_usdt":float(r[7]),"confirmed":str(r[8])=="1","instrument_id":inst_id,"market_type":"SPOT"}
   else:
    row={"timestamp_ms":int(r[0]),"open":float(r[1]),"high":float(r[2]),"low":float(r[3]),"close":float(r[4]),"volume_contracts":float(r[5]),"volume_base":float(r[6]),"volume_quote_usdt":float(r[7]),"confirmed":str(r[8])=="1","instrument_id":inst_id}
  except (TypeError,ValueError): continue
  out.append(row)
 return out

def fetch_instrument(inst_id: str, start_ms: int, end_ms: int, sleep_seconds: float=0.12, market_type: str="SWAP") -> list[dict]:
 if start_ms>=end_ms: raise ValueError("invalid_time_range")
 if market_type not in {"SWAP","SPOT"}: raise ValueError("unsupported_okx_market_type")
 rows_by_ts: dict[int,dict]={}
 recent=_get("/api/v5/market/candles",{"instId":inst_id,"bar":"1H","limit":"300"})
 for row in _parse(recent.get("data",[]),inst_id,market_type):
  if start_ms<=row["timestamp_ms"]<end_ms and row["confirmed"]: rows_by_ts[row["timestamp_ms"]]=row
 cursor=end_ms; pages=0
 while cursor>start_ms:
  payload=_get("/api/v5/market/history-candles",{"instId":inst_id,"bar":"1H","limit":str(HISTORY_PAGE_LIMIT),"after":str(cursor)})
  page=_parse(payload.get("data",[]),inst_id,market_type)
  if not page: break
  for row in page:
   if start_ms<=row["timestamp_ms"]<end_ms and row["confirmed"]: rows_by_ts[row["timestamp_ms"]]=row
  oldest=min(x["timestamp_ms"] for x in page)
  if oldest>=cursor: raise RuntimeError(f"okx_pagination_did_not_advance:{inst_id}:{cursor}")
  cursor=oldest; pages+=1
  if pages>250: raise RuntimeError(f"okx_pagination_page_limit:{inst_id}")
  if oldest<=start_ms: break
 return [rows_by_ts[k] for k in sorted(rows_by_ts)]

def fetch_universe(start_ms: int, end_ms: int, symbols: list[str]) -> dict:
 if len(symbols)!=9 or set(symbols)!=set(UNIVERSE): raise ValueError("exact_preregistered_nine_asset_universe_required")
 # Bounded parallelism overlaps network latency while the shared scheduler
 # keeps all instruments below the public endpoint request-rate ceiling.
 with ThreadPoolExecutor(max_workers=min(8,len(symbols))) as executor:
  futures={inst_id:executor.submit(fetch_instrument,inst_id,start_ms,end_ms) for inst_id in symbols}
  instruments={inst_id:futures[inst_id].result() for inst_id in symbols}
 return {"artifact_type":"cfss_research_ohlcv_v1","classification":"RESEARCH_ONLY","provider":"OKX_PUBLIC_MARKET_DATA","bar":"1H","start_ms":start_ms,"end_ms":end_ms,"retrieved_at_utc":datetime.now(timezone.utc).isoformat(),"instruments":instruments}

def quality_report(dataset: dict, now_ms: int|None=None) -> dict:
 now_ms=now_ms or int(datetime.now(timezone.utc).timestamp()*1000)
 results={}; all_valid=True
 instruments=dataset.get("instruments",{})
 actual_symbols=set(instruments)
 expected_symbols=set(UNIVERSE)
 missing_symbols=sorted(expected_symbols-actual_symbols)
 unexpected_symbols=sorted(actual_symbols-expected_symbols)
 fetch_errors=dataset.get("fetch_errors",{})
 all_valid=not missing_symbols and not unexpected_symbols and not fetch_errors
 for inst_id,rows in instruments.items():
  ts=[int(r["timestamp_ms"]) for r in rows]; unique=len(set(ts)); ordered=ts==sorted(ts)
  invalid=sum(1 for r in rows if not (0<r["low"]<=min(r["open"],r["close"])<=max(r["open"],r["close"])<=r["high"] and r["volume_quote_usdt"]>=0 and r["confirmed"]))
  ordered_unique=sorted(set(ts)); gaps=sum(1 for a,b in zip(ordered_unique,ordered_unique[1:]) if b-a!=BAR_MS)
  expected=max(0,(dataset["end_ms"]-dataset["start_ms"])//BAR_MS)
  coverage=100.0*unique/expected if expected else 0.0
  aligned=all((t-dataset["start_ms"])%BAR_MS==0 for t in ts) if ts else False
  latest=max(ts) if ts else None; age_hours=(now_ms-latest)/3_600_000 if latest else None
  ok=bool(rows) and unique==len(rows) and ordered and aligned and invalid==0 and coverage>=95.0 and age_hours is not None and age_hours<=3.0
  all_valid=all_valid and ok
  results[inst_id]={"rows":len(rows),"unique_timestamps":unique,"ordered":ordered,"hourly_grid_aligned":aligned,"invalid_ohlc_or_volume_rows":invalid,"hourly_gaps":gaps,"expected_rows":expected,"coverage_pct":round(coverage,4),"latest_timestamp_ms":latest,"latest_age_hours":round(age_hours,3) if age_hours is not None else None,"status":"PASS" if ok else "DEGRADED"}
 market_data_payload={k:dataset[k] for k in ("provider","bar","start_ms","end_ms","instruments")}
 market_data_sha256=hashlib.sha256(json.dumps(market_data_payload,sort_keys=True,separators=(",",":")).encode()).hexdigest()
 return {"classification":"RESEARCH_ONLY","status":"PASS" if all_valid and len(results)==9 else "DEGRADED","provider":"OKX_PUBLIC_MARKET_DATA","expected_instruments":list(UNIVERSE),"missing_instruments":missing_symbols,"unexpected_instruments":unexpected_symbols,"fetch_errors":fetch_errors,"instruments":results,"raw_payload_sha256":hashlib.sha256(json.dumps(dataset,sort_keys=True,separators=(",",":")).encode()).hexdigest(),"market_data_sha256":market_data_sha256,"limitations":["OHLCV only; funding and OI are not included in this artifact.","Single venue; not a provider-federation or production-eligibility assertion."]}

def save_dataset(dataset: dict,path: str|Path) -> None:
 p=Path(path); p.parent.mkdir(parents=True,exist_ok=True); p.write_text(json.dumps(dataset,allow_nan=False,separators=(",",":"))+"\n",encoding="utf-8")
def load_dataset(path: str|Path) -> dict:
 doc=json.loads(Path(path).read_text(encoding="utf-8"))
 if doc.get("classification")!="RESEARCH_ONLY" or doc.get("artifact_type")!="cfss_research_ohlcv_v1": raise ValueError("not_a_research_dataset")
 return doc
