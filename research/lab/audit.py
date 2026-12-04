"""Independent audit tooling for Lab V3 (research only). Subcommands:
  integrity <v3dir>                      raw sha256 vs manifest + independent rebuild of processed data (own parser, own funding mapping)
  run <proc_dir> <slip> <trunc 0|1> <out.pkl>   compute all 36 config return/trade sets (fund on/off); slip = extra per-side cost (ESTIMATED, default 0)
  analyze <out.pkl> ...                  see main()
Nothing here changes acceptance gates.
"""
import sys, os, json, math, hashlib, zipfile, io, pickle, itertools, numpy as np, pandas as pd
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import lab, lab2, wf
from lab import SYMS
def sha(p): return hashlib.sha256(open(p,"rb").read()).hexdigest()
# ---------- independent parser (deliberately NOT using ingest_vision) ----------
def own_read(path):
    z=zipfile.ZipFile(path); txt=z.read(z.namelist()[0]).decode().strip().split("\n"); rows=[]
    for ln in txt:
        c=ln.split(",")
        try: float(c[0])
        except ValueError: continue
        rows.append(c)
    return rows
def ts_ms(x): x=int(x); return x//1000 if x>=10**14 else x
def integrity(v3):
    man=json.load(open(f"{v3}/raw_manifest.json")); out={"files":len(man),"status_counts":{},"sha_mismatch":[],"missing_files":[]}
    for r in man:
        out["status_counts"][r["status"]]=out["status_counts"].get(r["status"],0)+1
        if r["status"] in("OK","CACHED"):
            p=f"{v3}/raw/{r['kind']}/{r['symbol']}/{r['url'].rsplit('/',1)[1]}"
            if not os.path.exists(p): out["missing_files"].append(p)
            elif sha(p)!=r["sha256"]: out["sha_mismatch"].append(p)
    out["symbols"]={}; fund_intervals={}; offsets={}
    for s in SYMS:
        K=[];F=[]
        for r in man:
            if r["symbol"]!=s or r["status"] not in("OK","CACHED"): continue
            p=f"{v3}/raw/{r['kind']}/{s}/{r['url'].rsplit('/',1)[1]}"; rows=own_read(p)
            if r["kind"]=="klines": K+=[(ts_ms(c[0]),*map(float,c[1:6]),float(c[9])) for c in rows]
            else:
                for c in rows: F.append((ts_ms(c[0]),float(c[2]),int(float(c[1])) if len(c)>2 else None))
        K=sorted(set(K)); t=np.array([k[0] for k in K]); a=np.array([k[1:] for k in K])
        fund=np.zeros(len(t)); 
        for ct,rate,iv_ in F:
            j=int(np.searchsorted(t,ct,side="right")-1)
            if j>=0 and ct<t[j]+4*3600000: fund[j]+=rate
            fund_intervals[iv_]=fund_intervals.get(iv_,0)+1; offsets[(ct%(4*3600000))//1000]=offsets.get((ct%(4*3600000))//1000,0)+1
        P=pd.read_parquet(f"{v3}/proc/{s}USDT_4h.parquet")
        same_t=(P.index.as_unit("ms").asi8==t).all() if len(P)==len(t) else False
        out["symbols"][s]=dict(rows_independent=len(t),rows_stored=len(P),timestamps_equal=bool(same_t),ohlcv_max_abs_diff=float(np.abs(P[["open","high","low","close","volume"]].values-a[:,:5]).max()) if same_t else None,
            taker_buy_max_abs_diff=float(np.abs(P.taker_buy_base.values-a[:,5]).max()) if same_t else None,funding_max_abs_diff=float(np.abs(P.fund.values-fund).max()) if same_t else None,funding_events=len(F))
    out["funding_interval_hours_counts"]={str(k):v for k,v in fund_intervals.items()}; out["funding_settlement_second_offset_within_4h_bar_counts_top"]=dict(sorted(offsets.items(),key=lambda x:-x[1])[:5])
    return out
# ---------- strategy runs ----------
def run(proc,slip,trunc,outp):
    lab.COST=0.0006+float(slip); D4,D1=wf.load_proc(proc)
    if int(trunc):
        cut=wf.WF_END+pd.Timedelta(days=1); D4={s:d[d.index<cut] for s,d in D4.items()}
        D1={}
        for s in SYMS:
            x=D4[s]; r=x.resample("1D").agg({"open":"first","high":"max","low":"min","close":"last","volume":"sum","fund":"sum","taker_buy_base":"count"}); D1[s]=r[r.taker_buy_base==6].drop(columns="taker_buy_base")
    runners=wf.names_and_runners(D4,D1); R={}
    for fund in (True,False):
        cols={};TR={}
        for i,(nm,fam,fn) in enumerate(runners):
            dr,T=fn(fund); cols[i]=dr.resample("1D").sum() if fam in("ichimoku","pullback","relstrength","H5") else dr; TR[i]=T
        R[fund]=(pd.DataFrame(cols).fillna(0),TR)
    pickle.dump(dict(names=[(r[0],r[1]) for r in runners],R=R,btc=D4["BTC"].close,slip=float(slip),trunc=int(trunc)),open(outp,"wb"))
# ---------- metrics ----------
def sortino(d): dd=d[d<0]; return float(d.mean()/math.sqrt((dd**2).sum()/len(d))*math.sqrt(365)) if len(dd) else float("nan")
def extra_metrics(M,TR,ids,wins):
    """replicates wf.evaluate selection; adds Sortino, avg win/loss, exposure, turnover."""
    st=[];trades=[]
    for w in wins:
        tr=M[(M.index>=w["train_start"])&(M.index<w["train_end"])]; te=M[(M.index>=w["test_start"])&(M.index<w["test_end"])]
        b=max(ids,key=lambda i:lab.sharpe(tr[i])); st.append(te[b]); trades+=[t for t in TR[b] if w["test_start"]<=t[1]<w["test_end"]]
    o=pd.concat(st); r=np.array([t[3] for t in trades]); w_=r[r>0]; l_=r[r<=0]; days=(o.index.max()-o.index.min()).days+1
    dur=sum((t[1]-t[0]).total_seconds()/86400 for t in trades)
    return dict(sortino=sortino(o),avg_win=float(w_.mean()) if len(w_) else None,avg_loss=float(l_.mean()) if len(l_) else None,payoff=float(w_.mean()/-l_.mean()) if len(w_) and len(l_) else None,
        expectancy=float(r.mean()),exposure_asset_days_per_calendar_day_per_asset=float(dur/days/9),turnover_round_trips_per_year=float(len(trades)/days*365),cost_drag_per_year_est=float(len(trades)/days*365*2*lab.COST),top5pct_trades_share_of_gross_profit=float(np.sort(w_)[::-1][:max(1,int(0.05*len(r)))].sum()/w_.sum()) if len(w_) else None),o,trades
def n_eff(span): 
    C=span.corr().values; n=C.shape[0]; rho=(C.sum()-n)/(n*(n-1)); return float(rho+(1-rho)*n),float(rho)
def dsr_table(o,span,fams_ids):
    out={}; var_sr=float(np.var([lab.sharpe(span[i])/math.sqrt(365) for i in span.columns])); ne,rho=n_eff(span)
    for N in (1,max(2,round(ne)),6,36): out[f"N={N}"]=float(lab.dsr_z(o.mean()/o.std(),len(o),N,max(var_sr,1e-9),float(o.skew()),float(o.kurt()+3))) if N>1 else float(lab.dsr_z(o.mean()/o.std(),len(o),2,1e-18,float(o.skew()),float(o.kurt()+3)))
    return out,ne,rho
def analyze(pkl):
    d=pickle.load(open(pkl,"rb")); names=d["names"]; N=len(names); wins=wf.windows(); btc=d["btc"]
    fams={f:[i for i,n in enumerate(names) if n[1]==f] for f in ("ichimoku","pullback","relstrength","H4","H5")}; fams["ALL36"]=list(range(N))
    M,TR=d["R"][True]; Mn,TRn=d["R"][False]
    primary=wf.evaluate(M,TR,fams,wins,btc,N); nof=wf.evaluate(Mn,TRn,fams,wins,btc,N)
    span=M[(M.index>=wf.FIRST_TEST)&(M.index<wf.WF_END)]; ex={}
    for f,ids in fams.items():
        e,o,tr=extra_metrics(M,TR,ids,wins); dt,ne,rho=dsr_table(o,span,ids); e["DSR_Z_sensitivity_to_trial_count"]=dt; ex[f]=e
    ret=dict(slip=d["slip"],trunc=d["trunc"],primary_with_funding=primary,no_funding_sensitivity={k:v["stitched"] for k,v in nof.items()},extra=ex,effective_trials=dict(N_eff=ne,mean_pairwise_corr=rho),
        windows_overview=[dict(window=i+1,train_start=w["train_start"],train_end_exclusive_of_embargo=w["train_end"],embargo_start=w["train_end"],embargo_end=w["test_start"],test_start=w["test_start"],test_end=w["test_end"],
            train_days=int(((M.index>=w["train_start"])&(M.index<w["train_end"])).sum()),test_days=int(((M.index>=w["test_start"])&(M.index<w["test_end"])).sum()),
            trades_by_family={f:primary[f]["windows"][i]["trades"] for f in primary},temporal_leakage=bool(not (w["train_end"]<w["test_start"]))) for i,w in enumerate(wins)])
    return ret,M,TR,names,btc,wins,fams
if __name__=="__main__":
    c=sys.argv[1]
    if c=="integrity": print(json.dumps(integrity(sys.argv[2]),indent=1))
    elif c=="run": run(*sys.argv[2:6])
