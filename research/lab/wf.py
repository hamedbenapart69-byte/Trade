"""Corrected rolling walk-forward evaluator. Fixed 38 historical configurations only; no new hypotheses."""
import sys, json, math, itertools
import numpy as np
import pandas as pd
sys.path.insert(0, __file__.rsplit("/",1)[0])
import lab, lab2
from lab import SYMS, sharpe, mdd, dsr_z, pbo_cscv

TRAIN_M, TEST_M, STEP_M, EMBARGO_D = 12, 3, 3, 7
FIRST_TEST = pd.Timestamp("2022-01-01")
WF_END = pd.Timestamp("2026-04-01")
HOLDOUT_START = WF_END

def load_proc(d):
    D4={s:pd.read_parquet(f"{d}/{s}USDT_4h.parquet") for s in SYMS}
    D1={}
    for s in SYMS:
        x=D4[s]
        r=x.resample("1D").agg({"open":"first","high":"max","low":"min","close":"last","volume":"sum","fund":"sum","taker_buy_base":"count"})
        D1[s]=r[r.taker_buy_base==6].drop(columns="taker_buy_base")
    return D4,D1

def windows():
    out=[]; t=FIRST_TEST
    while t+pd.DateOffset(months=TEST_M)<=WF_END:
        train_end=t-pd.Timedelta(days=EMBARGO_D)
        out.append(dict(train_start=t-pd.DateOffset(months=TRAIN_M),train_end=train_end,
            embargo_start=train_end,embargo_end=t,test_start=t,test_end=t+pd.DateOffset(months=TEST_M)))
        t+=pd.DateOffset(months=STEP_M)
    return out

def names_and_runners(D4,D1):
    out=[]
    for cfg in lab.CFG:
        out.append((f"v1:{cfg[0]}:{cfg[1]}","ichimoku" if cfg[0]=="ichimoku" else cfg[0],
            lambda fund,start,end,close,cfg=cfg: lab.run_cfg(D4,cfg,fund,start,end,close)))
    for e,lb in itertools.product([50,100,200],[20,60]):
        out.append((f"v2:H4:ema{e}_lb{lb}","H4",
            lambda fund,start,end,close,e=e,lb=lb: lab2.h4(D4,D1,e,lb,fund,start,end,close)))
    for N,stp,cp in itertools.product([20,55],[2.0,3.0],[0,1]):
        out.append((f"v2:H5:N{N}_stop{stp}_comp{cp}","H5",
            lambda fund,start,end,close,N=N,stp=stp,cp=cp: lab2.h5(D4,N,stp,cp,fund,start,end,close)))
    return out

def daily_compound(bar_returns):
    return (1.0+bar_returns).resample("1D").prod(min_count=6)-1.0

def trade_metrics(trades):
    raw=np.asarray([float(t[3]) for t in trades],dtype=float)
    r=raw[np.isfinite(raw)]
    invalid=int(len(raw)-len(r))
    if not len(r):
        return dict(n=0,raw_trade_count=int(len(raw)),invalid_trades=invalid,
            wr=None,pf=None,exp=None,avg_win=None,avg_loss=None)
    wins=r[r>0]; losses=r[r<=0]
    gp=float(wins.sum()); gl=float(-losses.sum())
    return dict(n=int(len(r)),raw_trade_count=int(len(raw)),invalid_trades=invalid,
        wr=float(len(wins)/len(r)),
        pf=float(gp/gl) if gl>0 else (float("inf") if gp>0 else None),
        exp=float(r.mean()),avg_win=float(wins.mean()) if len(wins) else None,
        avg_loss=float(-losses.mean()) if len(losses) else None)

def sortino(d):
    x=np.asarray(d,dtype=float); x=x[np.isfinite(x)]; downside=np.minimum(x,0.0)   # AUDIT FIX: NaN (invalid) days excluded, not propagated
    den=float(np.sqrt(np.mean(downside**2))) if len(x) else 0.0
    return float(np.mean(x)/den*math.sqrt(365)) if den>0 else None

def exposure_turnover(trades,days,family):
    if family=="relstrength" or not days:
        return dict(exposure=None,turnover=None,exposure_status="NOT_VERIFIED_WEIGHTED_LEGS")
    bars_held=sum(max(1,int((t[1]-t[0]).total_seconds()//14400)) for t in trades)
    exposure=float(bars_held/(len(SYMS)*days*6))
    turnover=float(2*len(trades)/(len(SYMS)*days))
    return dict(exposure=exposure,turnover=turnover,exposure_status="ESTIMATED_FROM_EQUAL_WEIGHT_TRADE_INTERVALS")

def window_metrics(daily,trades,family):
    tm=trade_metrics(trades); et=exposure_turnover(trades,len(daily),family)
    return dict(days=int(len(daily)),invalid_days=int(pd.Series(daily).isna().sum()),ret=float((1+daily).prod()-1),
        sharpe=sharpe(daily),sortino=sortino(daily),mdd=mdd(daily),
        trades=tm["n"],raw_trade_count=tm["raw_trade_count"],invalid_trades=tm["invalid_trades"],WR=tm["wr"],PF=tm["pf"],expectancy=tm["exp"],
        avg_win=tm["avg_win"],avg_loss=tm["avg_loss"],**et)

def evaluate(D4,D1,runners,fams,wins,btc,N):
    # Fixed-configuration matrix is used only for CSCV/DSR multiple-testing diagnostics.
    fixed_cols={}
    for i,(_,_,fn) in enumerate(runners):
        dr,_=fn(True,FIRST_TEST,WF_END,True)
        fixed_cols[i]=daily_compound(dr)
    fixed=pd.DataFrame(fixed_cols).fillna(0.0)
    span=fixed[(fixed.index>=FIRST_TEST)&(fixed.index<WF_END)]
    var_sr=float(np.var([sharpe(span[i])/math.sqrt(365) for i in span.columns]))
    results={}
    for family,ids in fams.items():
        wrows=[]; stitched=[]; all_trades=[]; regime_returns={}
        for w in wins:
            train_candidates={}
            for i in ids:
                dr,_=runners[i][2](True,w["train_start"],w["train_end"],True)
                td=daily_compound(dr)
                td=td[(td.index>=w["train_start"])&(td.index<w["train_end"])]
                train_candidates[i]=td
            best=max(ids,key=lambda i:sharpe(train_candidates[i]))
            test_dr,test_trades=runners[best][2](True,w["test_start"],w["test_end"],True)
            test_daily=daily_compound(test_dr)
            test_daily=test_daily[(test_daily.index>=w["test_start"])&(test_daily.index<w["test_end"])]
            stitched.append(test_daily); all_trades.extend(test_trades)
            b=btc[(btc.index>=w["test_start"])&(btc.index<w["test_end"])]
            btc_ret=float(b.iloc[-1]/b.iloc[0]-1) if len(b)>1 else 0.0
            regime="bull" if btc_ret>0.20 else "bear" if btc_ret<-0.20 else "sideways"
            tm=trade_metrics(test_trades)
            wrows.append(dict(train_start=str(w["train_start"]),train_end_exclusive=str(w["train_end"]),
                embargo_start=str(w["embargo_start"]),embargo_end_exclusive=str(w["embargo_end"]),
                test_start=str(w["test_start"]),test_end_exclusive=str(w["test_end"]),
                train_observations=int(len(train_candidates[best])),test_observations=int(len(test_daily)),
                selected=best,train_sharpe=sharpe(train_candidates[best]),
                test_ret=float((1+test_daily).prod()-1),test_sharpe=sharpe(test_daily),
                trades=tm["n"],wr=tm["wr"],pf=tm["pf"],btc_ret=btc_ret,regime=regime))
            regime_returns.setdefault(regime,[]).append((test_daily,test_trades))
        o=pd.concat(stitched).sort_index()
        tm=trade_metrics(all_trades)
        z=dsr_z(o.mean()/o.std() if o.std()>0 else 0,len(o),N,max(var_sr,1e-9),
            float(o.skew()),float(o.kurt()+3))
        pbo=pbo_cscv(span[ids].values)
        gates={"WR>0.5":bool(tm["wr"] is not None and tm["wr"]>0.5),
            "PF>1.4":bool(tm["pf"] is not None and tm["pf"]>1.4),
            "PBO<0.4":bool(pbo<0.4),"DSR_Z>1":bool(z>1)}
        byreg={}
        for regime,items in regime_returns.items():
            rr=pd.concat([x[0] for x in items]).sort_index()
            tt=[t for x in items for t in x[1]]
            byreg[regime]=dict(windows=len(items),**window_metrics(rr,tt,family))
        overall=window_metrics(o,all_trades,family)
        overall.update(DSR_Z=z,PBO=pbo,GATES=gates,PASS_ALL=all(gates.values()),
            windows_profitable=f"{sum(x['test_ret']>0 for x in wrows)}/{len(wrows)}")
        results[family]=dict(stitched=overall,by_regime=byreg,windows=wrows)
    return results

def clean(o):
    if isinstance(o,dict): return {k:clean(v) for k,v in o.items()}
    if isinstance(o,(list,tuple)): return [clean(v) for v in o]
    if isinstance(o,(float,np.floating)): return None if not math.isfinite(o) else float(o)
    if isinstance(o,(np.bool_,)): return bool(o)
    if isinstance(o,(np.integer,)): return int(o)
    return str(o) if isinstance(o,pd.Timestamp) else o

def main(d,out):
    D4,D1=load_proc(d); runners=names_and_runners(D4,D1); wins=windows()
    N=len(runners); btc=D4["BTC"].close
    fams={"ichimoku":[i for i,r in enumerate(runners) if r[1]=="ichimoku"],
        "pullback":[i for i,r in enumerate(runners) if r[1]=="pullback"],
        "relstrength":[i for i,r in enumerate(runners) if r[1]=="relstrength"],
        "H4":[i for i,r in enumerate(runners) if r[1]=="H4"],
        "H5":[i for i,r in enumerate(runners) if r[1]=="H5"],
        "ALL38":list(range(N))}
    primary=evaluate(D4,D1,runners,fams,wins,btc,N)
    anypass=[f for f,v in primary.items() if v["stitched"]["PASS_ALL"]]
    result=dict(protocol=dict(train_months=TRAIN_M,test_months=TEST_M,step_months=STEP_M,
        embargo_days=EMBARGO_D,first_test=FIRST_TEST,wf_end=WF_END,n_windows=len(wins),
        costs="fees 0.06%/side; funding settled at 4h bar open on pre-existing positions; slippage NOT separately modelled",
        n_trials=N,regime_rule="window BTC return >+20% bull, <-20% bear, else sideways"),
        registry=[dict(id=i,name=r[0],family=r[1]) for i,r in enumerate(runners)],
        primary_with_funding=primary,
        holdout=dict(start=HOLDOUT_START,status="COMPROMISED_BY_PRIOR_V1_V2_OOS_USE",
            families_passing_wf=anypass))
    json.dump(clean(result),open(out,"w"),indent=1)
    print("N windows",len(wins),"N trials",N)
    for f,v in primary.items():
        print("FAMILY",f,v["stitched"])
        print("REGIMES",f,v["by_regime"])
        for row in v["windows"]:
            print("WINDOW",f,row)

if __name__=="__main__": main(sys.argv[1],sys.argv[2])
