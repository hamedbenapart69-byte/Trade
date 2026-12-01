"""Reproducible, restartable Binance Vision ingestion (USDT-M futures, instrument = <SYM>USDT perpetual).
raw/  : immutable monthly zips + sha256 manifest (verified against Vision's own .CHECKSUM). Never rewritten if hash matches.
proc/ : processed 4h parquet per symbol (klines + OBSERVED funding) + quality.json. Missing data is NEVER interpolated.
Usage: python3 ingest_vision.py <outdir> [start=2020-01] [end=2026-10]
"""
import sys, os, io, json, hashlib, zipfile, time, urllib.request, urllib.error, datetime as dt
from concurrent.futures import ThreadPoolExecutor
import pandas as pd, numpy as np
BASE="https://data.binance.vision/data/futures/um/monthly"
SYMS=["BTC","ETH","SOL","BNB","XRP","DOGE","ADA","LINK","AVAX"]
def months(a,b):
    y,m=map(int,a.split("-")); y2,m2=map(int,b.split("-")); out=[]
    while (y,m)<=(y2,m2): out.append(f"{y}-{m:02d}"); y,m=(y+1,1) if m==12 else (y,m+1)
    return out
def get(url,retries=3,timeout=60):
    for k in range(retries):
        try:
            with urllib.request.urlopen(urllib.request.Request(url,headers={"User-Agent":"cfss-research/1"}),timeout=timeout) as r: return r.status,r.read()
        except urllib.error.HTTPError as e:
            if e.code==404: return 404,b""
            err=f"HTTP {e.code}"
        except Exception as e: err=type(e).__name__+":"+str(e)[:80]
        time.sleep(1.5*(k+1))
    return -1,err.encode()
def fetch(task,raw):
    kind,sym,mo=task; name=f"{sym}USDT-{'4h' if kind=='klines' else 'fundingRate'}-{mo}.zip"
    url=f"{BASE}/{'klines/'+sym+'USDT/4h' if kind=='klines' else 'fundingRate/'+sym+'USDT'}/{name}"; path=f"{raw}/{kind}/{sym}/{name}"
    rec={"kind":kind,"symbol":sym,"month":mo,"url":url}
    if os.path.exists(path):   # restartable; immutable
        b=open(path,"rb").read(); rec.update(status="CACHED",sha256=hashlib.sha256(b).hexdigest(),bytes=len(b)); return rec
    st,b=get(url)
    if st==404: rec.update(status="NOT_FOUND"); return rec
    if st!=200: rec.update(status="ERROR",error=b.decode()[:120]); return rec
    cs_st,cs=get(url+".CHECKSUM"); h=hashlib.sha256(b).hexdigest()
    ok = cs_st==200 and cs.decode().split()[0]==h
    if not ok: rec.update(status="CHECKSUM_MISMATCH" if cs_st==200 else "NO_CHECKSUM",sha256=h,bytes=len(b)); 
    if cs_st==200 and not ok: return rec
    os.makedirs(os.path.dirname(path),exist_ok=True); open(path,"wb").write(b)
    rec.update(status="OK" if ok else "OK_UNVERIFIED",sha256=h,bytes=len(b),retrieved_at_utc=dt.datetime.now(dt.timezone.utc).isoformat(timespec="seconds")); return rec
def read_zip_csv(path):
    z=zipfile.ZipFile(path); raw=z.read(z.namelist()[0]).decode()
    first=raw.split("\n",1)[0].split(",")[0]; return pd.read_csv(io.StringIO(raw),header=0 if not first.strip().lstrip("-").isdigit() else None)
def norm_ts(t):
    t=pd.Series(t).astype("int64"); return t.where(t<10**14,t//1000)   # us -> ms
def parse_klines(df):
    df=df.iloc[:,:12].copy(); df.columns=["open_time","open","high","low","close","volume","close_time","quote_volume","trades","taker_buy_base","taker_buy_quote","ignore"]
    df["open_time"]=norm_ts(df.open_time); return df.drop(columns=["close_time","ignore"])
def parse_funding(df):
    df=df.copy(); df.columns=["calc_time","interval_h","rate"][:df.shape[1]]; df["calc_time"]=norm_ts(df.calc_time); return df
def validate_klines(k,step_ms=4*3600*1000):
    k=k.sort_values("open_time"); dup=int(k.open_time.duplicated().sum()); k=k.drop_duplicates("open_time")
    d=np.diff(k.open_time.values); gap_idx=np.where(d!=step_ms)[0]
    gaps=int(len(gap_idx)); missing=int(((d-step_ms)//step_ms)[gap_idx].sum()) if gaps else 0
    gap_intervals=[dict(previous_open_time=str(pd.to_datetime(k.open_time.iloc[i],unit="ms")),
        next_open_time=str(pd.to_datetime(k.open_time.iloc[i+1],unit="ms")),
        missing_bars=int((d[i]//step_ms)-1)) for i in gap_idx if d[i]>step_ms]
    bad=int(((k.high<k[["open","close"]].max(axis=1))|(k.low>k[["open","close"]].min(axis=1))|(k.low<=0)|k[["open","high","low","close","volume"]].isna().any(axis=1)).sum())
    return k,dict(rows=len(k),first=str(pd.to_datetime(k.open_time.iloc[0],unit="ms")),last=str(pd.to_datetime(k.open_time.iloc[-1],unit="ms")),duplicates=dup,gap_events=gaps,missing_bars=missing,gap_intervals=gap_intervals,ohlc_violations=bad)
def attach_funding(k, fdf, available_months, invalid_intervals=None, duplicate_times=None):
    """Attach observed funding; missing monthly archives remain NaN, never zero."""
    out=k.copy()
    out["bar"]=out.open_time
    if len(fdf):
        f4=(fdf.assign(bar=(fdf.calc_time//(4*3600000))*(4*3600000))
            .groupby("bar").rate.sum())
        event_months=set(pd.to_datetime(fdf.calc_time,unit="ms").dt.strftime("%Y-%m"))
    else:
        f4=pd.Series(dtype=float)
        event_months=set()
    mapped=out.bar.map(f4).fillna(0.0)  # zero only means no event inside a month with observed funding events
    months=pd.to_datetime(out.open_time,unit="ms").dt.strftime("%Y-%m")
    available=months.isin(set(available_months).intersection(event_months))
    out["fund"]=mapped.where(available,np.nan)
    anomaly_mask=pd.Series(False,index=out.index)
    for start_ms,end_ms in (invalid_intervals or []):
        anomaly_mask |= (out.open_time>int(start_ms)) & (out.open_time<=int(end_ms))
    duplicate_mask=pd.Series(False,index=out.index)
    for event_ms in (duplicate_times or []):
        bar=(int(event_ms)//(4*3600000))*(4*3600000)
        duplicate_mask |= out.open_time==bar
    out.loc[anomaly_mask|duplicate_mask,"fund"]=np.nan
    unavailable=(~available)|anomaly_mask|duplicate_mask
    return out, {"funding_coverage_ratio":float((~unavailable).mean()) if len(unavailable) else 0.0,
        "funding_unavailable_bars":int(unavailable.sum()),
        "funding_interval_anomaly_bars":int(anomaly_mask.sum()),
        "funding_duplicate_event_bars":int(duplicate_mask.sum())}

def main(out,a="2020-01",b="2026-10"):
    raw=f"{out}/raw"; proc=f"{out}/proc"; os.makedirs(proc,exist_ok=True)
    tasks=[(k,s,m) for s in SYMS for k in ("klines","fundingRate") for m in months(a,b)]
    with ThreadPoolExecutor(8) as ex: recs=list(ex.map(lambda t: fetch(t,raw),tasks))
    json.dump(recs,open(f"{out}/raw_manifest.json","w"),indent=0)
    from collections import Counter; summ=Counter(r["status"] for r in recs); print("download status",dict(summ))
    probe={}   # feasibility probes for OI (daily 'metrics' files) — not ingested in v3
    st,_=get("https://data.binance.vision/data/futures/um/daily/metrics/BTCUSDT/BTCUSDT-metrics-2024-01-02.zip",retries=1); probe["OI_metrics_daily_sample_http"]=st
    quality={"source":"data.binance.vision futures/um monthly","instrument":"USDT-M perpetual klines 4h + fundingRate","period_requested":[a,b],"status_counts":dict(summ),"probes":probe,"symbols":{}}
    for s in SYMS:
        ks=[parse_klines(read_zip_csv(f"{raw}/klines/{s}/{r['url'].rsplit('/',1)[1]}")) for r in recs if r["kind"]=="klines" and r["symbol"]==s and r["status"] in("OK","CACHED","OK_UNVERIFIED")]
        fs=[parse_funding(read_zip_csv(f"{raw}/fundingRate/{s}/{r['url'].rsplit('/',1)[1]}")) for r in recs if r["kind"]=="fundingRate" and r["symbol"]==s and r["status"] in("OK","CACHED","OK_UNVERIFIED")]
        if not ks: quality["symbols"][s]={"status":"UNAVAILABLE"}; continue
        k,q=validate_klines(pd.concat(ks))
        fraw=pd.concat(fs).sort_values("calc_time") if fs else pd.DataFrame(columns=["calc_time","rate","interval_h"])
        funding_duplicates=int(fraw.calc_time.duplicated().sum()) if len(fraw) else 0
        fdf=fraw.drop_duplicates("calc_time",keep="first")
        funding_interval_anomalies=[]; bad_idx=np.array([],dtype=int)
        if len(fdf)>1 and "interval_h" in fdf:
            delta_h=np.diff(fdf.calc_time.values)/3600000.0
            expected_h=pd.to_numeric(fdf.interval_h.iloc[:-1],errors="coerce").values
            bad_idx=np.where(np.isfinite(expected_h)&(np.abs(delta_h-expected_h)>(1.0/60.0)))[0]
            funding_interval_anomalies=[dict(previous_calc_time=str(pd.to_datetime(fdf.calc_time.iloc[i],unit="ms")),
                next_calc_time=str(pd.to_datetime(fdf.calc_time.iloc[i+1],unit="ms")),
                observed_hours=float(delta_h[i]),reported_interval_hours=float(expected_h[i])) for i in bad_idx[:100]]
        invalid_funding_intervals=[(int(fdf.calc_time.iloc[i]),int(fdf.calc_time.iloc[i+1])) for i in bad_idx]
        duplicate_funding_times=(fraw.loc[fraw.calc_time.duplicated(keep=False),"calc_time"].astype("int64").unique().tolist()
            if len(fraw) else [])
        available_funding_months={r["month"] for r in recs if r["kind"]=="fundingRate" and r["symbol"]==s and r["status"] in("OK","CACHED","OK_UNVERIFIED")}
        k,funding_coverage=attach_funding(k,fdf,available_funding_months,invalid_funding_intervals,duplicate_funding_times)
        q.update(funding_coverage)
        q["funding_available_months"]=sorted(available_funding_months)
        q["funding_events"]=int(len(fdf)); q["funding_duplicate_events"]=funding_duplicates
        q["funding_interval_anomaly_count"]=int(len(bad_idx)) if len(fdf)>1 and "interval_h" in fdf else 0
        q["funding_interval_anomalies_sample"]=funding_interval_anomalies[:10]
        q["funding_months_missing"]=sorted({r["month"] for r in recs if r["kind"]=="fundingRate" and r["symbol"]==s and r["status"] not in("OK","CACHED","OK_UNVERIFIED")})
        q["kline_months_missing"]=sorted({r["month"] for r in recs if r["kind"]=="klines" and r["symbol"]==s and r["status"] not in("OK","CACHED","OK_UNVERIFIED")})
        k.index=pd.to_datetime(k.open_time,unit="ms")
        processed_path=f"{proc}/{s}USDT_4h.parquet"
        k[["open","high","low","close","volume","taker_buy_base","fund"]].astype(float).to_parquet(processed_path)
        processed_bytes=open(processed_path,"rb").read()
        q["processed_sha256"]=hashlib.sha256(processed_bytes).hexdigest()
        q["processed_bytes"]=len(processed_bytes)
        quality["symbols"][s]=q; print(s,q)
    json.dump(quality,open(f"{out}/quality.json","w"),indent=1); return 0 if any(v.get("rows") for v in quality["symbols"].values()) else 2
if __name__=="__main__": sys.exit(main(*sys.argv[1:]))
