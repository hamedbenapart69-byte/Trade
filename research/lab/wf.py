"""Rolling walk-forward evaluation (research only). Windows/gates/trials fixed BEFORE results (see docs/research/walk-forward-methodology.md).
Trials: all 36 configs ever tested (v1: 24, v2: 12) -> N=36 for DSR/PBO. No new hypotheses in v3.
Usage: python3 wf.py <proc_dir> <out_json>
"""
import sys, json, math, itertools, numpy as np, pandas as pd
sys.path.insert(0, __file__.rsplit("/",1)[0]); import lab, lab2
from lab import SYMS, stats, sharpe, mdd, dsr_z, pbo_cscv
TRAIN_M, TEST_M, STEP_M, EMBARGO_D = 12, 3, 3, 7
FIRST_TEST = pd.Timestamp("2022-01-01"); WF_END = pd.Timestamp("2026-04-01"); HOLDOUT_START = WF_END   # holdout = [2026-04-01, end]; NOT evaluated unless WF gates pass
def load_proc(d):
    D4={}
    for s in SYMS: D4[s]=pd.read_parquet(f"{d}/{s}USDT_4h.parquet")
    D1={}
    for s in SYMS:
        x=D4[s]; r=x.resample("1D").agg({"open":"first","high":"max","low":"min","close":"last","volume":"sum","fund":"sum","taker_buy_base":"count"}); D1[s]=r[r.taker_buy_base==6].drop(columns="taker_buy_base")
    return D4,D1
def windows():
    w=[]; t=FIRST_TEST
    while t+pd.DateOffset(months=TEST_M)<=WF_END:
        w.append(dict(train_start=t-pd.DateOffset(months=TRAIN_M),train_end=t-pd.Timedelta(days=EMBARGO_D),test_start=t,test_end=t+pd.DateOffset(months=TEST_M))); t+=pd.DateOffset(months=STEP_M)
    return w
def names_and_runners(D4,D1):
    out=[]
    for cfg in lab.CFG: out.append((f"v1:{cfg[0]}:{cfg[1]}",cfg[0],lambda f,cfg=cfg: lab.run_cfg(D4,cfg,f)))
    for e,lb in itertools.product([50,100,200],[20,60]): out.append((f"v2:H4:ema{e}_lb{lb}","H4",lambda f,e=e,lb=lb: lab2.h4(D1,e,lb,f)))
    for N,stp,cp in itertools.product([20,55],[2.0,3.0],[0,1]): out.append((f"v2:H5:N{N}_stop{stp}_comp{cp}","H5",lambda f,N=N,stp=stp,cp=cp: lab2.h5(D4,N,stp,cp,f)))
    return out
def clean(o):
    if isinstance(o,dict): return {k:clean(v) for k,v in o.items()}
    if isinstance(o,(list,tuple)): return [clean(v) for v in o]
    if isinstance(o,(float,np.floating)): return None if not math.isfinite(o) else float(o)
    if isinstance(o,(np.bool_,)): return bool(o)
    if isinstance(o,(np.integer,)): return int(o)
    return o if not isinstance(o,pd.Timestamp) else str(o)
def evaluate(M,TR,fams,wins,btc,N):
    res={}; 
    span=M[(M.index>=FIRST_TEST)&(M.index<WF_END)]
    for fam,ids in fams.items():
        wrows=[]; stitched=[]; strades=[]
        for w in wins:
            tr=M[(M.index>=w["train_start"])&(M.index<w["train_end"])]; te=M[(M.index>=w["test_start"])&(M.index<w["test_end"])]
            assert tr.index.max()<w["test_start"]
            best=max(ids,key=lambda i:sharpe(tr[i])); o=te[best]; stitched.append(o)
            tt=[t for t in TR[best] if w["test_start"]<=t[1]<w["test_end"]]; strades+=tt; st=stats(tt)
            b=btc[(btc.index>=w["test_start"])&(btc.index<w["test_end"])]; br=float(b.iloc[-1]/b.iloc[0]-1); reg="bull" if br>0.20 else "bear" if br<-0.20 else "sideways"
            wrows.append(dict(test_start=w["test_start"],test_end=w["test_end"],selected=best,train_sharpe=sharpe(tr[best]),test_ret=float((1+o).prod()-1),test_sharpe=sharpe(o),trades=st["n"],wr=st["wr"],pf=st["pf"],btc_ret=br,regime=reg))
        o=pd.concat(stitched); st=stats(strades); var_sr=float(np.var([sharpe(span[i])/math.sqrt(365) for i in span.columns]))
        z=dsr_z(o.mean()/o.std() if o.std()>0 else 0,len(o),N,max(var_sr,1e-9),float(o.skew()),float(o.kurt()+3)); pbo=pbo_cscv(span[ids].values)
        g={"WR>0.5":bool(st["wr"]>0.5),"PF>1.4":bool(st["pf"]>1.4),"PBO<0.4":bool(pbo<0.4),"DSR_Z>1":bool(z>1)}
        byreg={}
        for r in ("bull","bear","sideways"):
            ws=[x for x in wrows if x["regime"]==r]
            if ws:
                tt=[t for t in strades if any(x["test_start"]<=t[1]<x["test_end"] for x in ws)]; rs=pd.concat([o[(o.index>=x["test_start"])&(o.index<x["test_end"])] for x in ws])
                byreg[r]=dict(windows=len(ws),ret=float((1+rs).prod()-1),sharpe=sharpe(rs),**{("trade_"+k):v for k,v in stats(tt).items()})
        res[fam]=dict(stitched=dict(days=len(o),ret=float((1+o).prod()-1),sharpe=sharpe(o),mdd=mdd(o),trades=st["n"],WR=st["wr"],PF=st["pf"],expectancy=st["exp"],DSR_Z=z,PBO=pbo,GATES=g,PASS_ALL=all(g.values()),windows_profitable=f"{sum(1 for x in wrows if x['test_ret']>0)}/{len(wrows)}"),by_regime=byreg,windows=wrows)
    return res
def main(d,out):
    D4,D1=load_proc(d); runners=names_and_runners(D4,D1); wins=windows(); N=len(runners); btc=D4["BTC"].close
    Ms={}; TRs={}
    for fund in (True,False):
        cols={}; TR={}
        for i,(nm,fam,fn) in enumerate(runners):
            dr,T=fn(fund); cols[i]=dr.resample("1D").sum() if fam in("ichimoku","pullback","relstrength","H5") else dr; TR[i]=T
        Ms[fund]=pd.DataFrame(cols).fillna(0); TRs[fund]=TR
    fams={"ichimoku":[i for i,r in enumerate(runners) if r[1]=="ichimoku"],"pullback":[i for i,r in enumerate(runners) if r[1]=="pullback"],"relstrength":[i for i,r in enumerate(runners) if r[1]=="relstrength"],"H4":[i for i,r in enumerate(runners) if r[1]=="H4"],"H5":[i for i,r in enumerate(runners) if r[1]=="H5"],"ALL36":list(range(N))}
    primary=evaluate(Ms[True],TRs[True],fams,wins,btc,N); nofund=evaluate(Ms[False],TRs[False],fams,wins,btc,N)
    anypass=[f for f,v in primary.items() if v["stitched"]["PASS_ALL"]]
    res_out=dict(protocol=dict(train_months=TRAIN_M,test_months=TEST_M,step_months=STEP_M,embargo_days=EMBARGO_D,first_test=FIRST_TEST,wf_end=WF_END,n_windows=len(wins),costs="fees 0.06%/side MODELED; funding OBSERVED (Binance Vision fundingRate) charged on bars held; slippage NOT separately modelled (inside the 0.06%)",n_trials=N,regime_rule="window BTC return >+20% bull, <-20% bear, else sideways (reporting label)"),
        registry=[dict(id=i,name=r[0],family=r[1]) for i,r in enumerate(runners)],primary_with_funding=primary,sensitivity_no_funding={k:v["stitched"] for k,v in nofund.items()},
        holdout=dict(start=HOLDOUT_START,status="UNTOUCHED_NOT_EVALUATED" if not anypass else "ELIGIBLE_FOR_SINGLE_EVALUATION",families_passing_wf=anypass))
    json.dump(clean(res_out),open(out,"w"),indent=1)
    print("N windows",len(wins))
    for f,v in primary.items(): s=v["stitched"]; print(f,{k:(round(x,3) if isinstance(x,float) else x) for k,x in s.items() if k!="GATES"},s["GATES"])
if __name__=="__main__": main(sys.argv[1],sys.argv[2])
