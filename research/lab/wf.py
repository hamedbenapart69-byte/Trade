"""Corrected rolling walk-forward evaluator. Fixed 38 historical configurations only; no new hypotheses."""
import sys, json, math, itertools, hashlib
from pathlib import Path
import numpy as np
import pandas as pd
sys.path.insert(0, __file__.rsplit("/",1)[0])
import lab, lab2
from lab import SYMS, sharpe, mdd, dsr_z, pbo_cscv

TRAIN_M, TEST_M, STEP_M, EMBARGO_D = 12, 3, 3, 7
FIRST_TEST = pd.Timestamp("2022-01-01")
# The prior V1/V2 OOS split began 2025-11-10. V2 was designed after that OOS
# was observed, so all data from that date onward is excluded from this replay.
KNOWN_CONTAMINATION_START = pd.Timestamp("2025-11-10")
WF_END = pd.Timestamp("2025-10-01")  # exclusive; last clean 3-month test ends here
PROSPECTIVE_HOLDOUT_START = pd.Timestamp("2026-12-01")  # no observations from this period are loaded

COST_BASIS_OPTIONS = {
    # Commission 0.04% and slippage 0.02%; owner must choose the basis.
    "A": {"per_side":0.0006,"label":"commission 0.04%/side + slippage 0.02%/side"},
    "B": {"per_side":0.0003,"label":"commission 0.04% round-trip + slippage 0.02% round-trip"},
    "C": {"per_side":0.0005,"label":"commission 0.04%/side + slippage 0.02% round-trip"},
}

def resolve_cost_basis(basis):
    return COST_BASIS_OPTIONS.get(str(basis).upper()) if basis is not None else None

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
    daily=(1.0+bar_returns).resample("1D").prod(min_count=6)-1.0
    return daily.replace([np.inf,-np.inf],np.nan)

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
    x=np.asarray(d,dtype=float); downside=np.minimum(x,0.0)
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
    raw=pd.Series(daily,dtype=float)
    valid=raw[np.isfinite(raw.to_numpy(dtype=float))]
    expected=int(len(raw)); observed=int(len(valid)); missing=expected-observed
    tm=trade_metrics(trades)
    if family=="relstrength":
        # Existing leg trade returns omit rebalancing weights and funding cashflows.
        tm.update(wr=None,pf=None,exp=None,avg_win=None,avg_loss=None)
    et=exposure_turnover(trades,observed,family)
    return dict(days=expected,valid_days=observed,missing_days=missing,
        coverage_ratio=float(observed/expected) if expected else 0.0,
        path_status="COMPLETE" if missing==0 else "INCOMPLETE_DATA",
        ret=float((1+valid).prod()-1) if observed else None,
        sharpe=sharpe(valid) if observed>1 else None,
        sortino=sortino(valid) if observed else None,
        mdd=mdd(valid) if observed else None,
        trades=tm["n"],raw_trade_count=tm["raw_trade_count"],invalid_trades=tm["invalid_trades"],
        WR=tm["wr"],PF=tm["pf"],expectancy=tm["exp"],
        avg_win=tm["avg_win"],avg_loss=tm["avg_loss"],**et)

def persist_fixed_evidence(fixed, trade_rows, runners, evidence_dir, cost_basis):
    """Persist deterministic per-config daily returns and symbol-level trade ledger."""
    out=Path(evidence_dir)
    out.mkdir(parents=True,exist_ok=True)
    matrix=fixed.copy()
    matrix.columns=[runners[int(i)][0] for i in matrix.columns]
    matrix.index.name="date_utc"
    matrix_path=out/"fixed_config_daily_returns.parquet"
    matrix.to_parquet(matrix_path,index=True)
    matrix_bytes=matrix_path.read_bytes()

    ledger_path=out/"fixed_config_trade_ledger.jsonl"
    ordered=sorted(trade_rows,key=lambda r:(r["config_id"],r["entry_time"],r["exit_time"],r["symbol"]))
    with ledger_path.open("w",encoding="utf-8",newline="\n") as f:
        for row in ordered:
            f.write(json.dumps(row,sort_keys=True,separators=(",",":"),allow_nan=False)+"\n")
    ledger_bytes=ledger_path.read_bytes()
    manifest={
        "schema_version":1,
        "evidence_class":"SENSITIVITY_OR_RESEARCH_ONLY_NOT_STRATEGY_ACCEPTANCE",
        "cost_basis":cost_basis,
        "date_start":str(matrix.index.min()) if len(matrix.index) else None,
        "date_last_inclusive":str(matrix.index.max()) if len(matrix.index) else None,
        "config_count":int(matrix.shape[1]),
        "daily_rows":int(matrix.shape[0]),
        "missing_cells":int(matrix.isna().sum().sum()),
        "matrix_file":matrix_path.name,
        "matrix_sha256":hashlib.sha256(matrix_bytes).hexdigest(),
        "matrix_bytes":len(matrix_bytes),
        "trade_ledger_file":ledger_path.name,
        "trade_ledger_records":len(ordered),
        "trade_ledger_missing_symbol_records":sum(1 for x in ordered if not x.get("symbol")),
        "trade_ledger_not_verified_return_records":sum(1 for x in ordered if x.get("net_return") is None),
        "trade_ledger_sha256":hashlib.sha256(ledger_bytes).hexdigest(),
        "trade_ledger_bytes":len(ledger_bytes),
        "registry":[{"id":i,"name":r[0],"family":r[1]} for i,r in enumerate(runners)]
    }
    manifest_path=out/"evidence_manifest.json"
    manifest_path.write_text(json.dumps(manifest,indent=2,sort_keys=True)+"\n",encoding="utf-8")
    return manifest

def trade_ledger_record(config_id,name,family,trade):
    """Normalize one trade without mislabelling unavailable PnL as a valid return."""
    raw_return=float(trade[3])
    if family=="relstrength":
        net_return=None
        return_status="NOT_VERIFIED_WEIGHTED_LEG_PNL"
    elif not math.isfinite(raw_return):
        net_return=None
        return_status="NOT_VERIFIED_NONFINITE_TRADE_RETURN"
    else:
        net_return=raw_return
        return_status="VERIFIED_ENGINE_TRADE_RETURN"
    return {
        "config_id":int(config_id),"config_name":name,"family":family,
        "entry_time":str(trade[0]),"exit_time":str(trade[1]),
        "side":int(trade[2]),"net_return":net_return,
        "return_status":return_status,
        "symbol":str(trade[4]) if len(trade)>4 and trade[4] is not None else None
    }

def evaluate(D4,D1,runners,fams,wins,btc,N,evidence_dir=None,cost_basis=None):
    # Fixed-configuration matrix is used only for CSCV/DSR multiple-testing diagnostics.
    fixed_cols={}
    fixed_trade_rows=[]
    for i,(name,family,fn) in enumerate(runners):
        dr,trades=fn(True,FIRST_TEST,WF_END,True)
        fixed_cols[i]=daily_compound(dr)
        for t in trades:
            fixed_trade_rows.append(trade_ledger_record(i,name,family,t))
    fixed=pd.DataFrame(fixed_cols).replace([np.inf,-np.inf],np.nan)
    fixed=fixed[(fixed.index>=FIRST_TEST)&(fixed.index<WF_END)]
    if evidence_dir is not None:
        persist_fixed_evidence(fixed,fixed_trade_rows,runners,evidence_dir,cost_basis)
    # CSCV requires identical observation dates for every trial. Never turn missing data into zero returns.
    span=fixed.dropna(how="any")
    if len(span)<16:
        raise ValueError(f"Insufficient common complete days for CSCV: {len(span)}")
    common_coverage=float(len(span)/len(fixed)) if len(fixed) else 0.0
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
            # Select on the same complete training dates for every eligible configuration.
            train_matrix=pd.DataFrame(train_candidates).replace([np.inf,-np.inf],np.nan).dropna(how="any")
            if len(train_matrix)<2:
                raise ValueError(f"Insufficient common training observations in window {w['test_start']}")
            best=max(ids,key=lambda i:sharpe(train_matrix[i]))
            test_dr,test_trades=runners[best][2](True,w["test_start"],w["test_end"],True)
            test_daily=daily_compound(test_dr)
            test_daily=test_daily[(test_daily.index>=w["test_start"])&(test_daily.index<w["test_end"])]
            stitched.append(test_daily); all_trades.extend(test_trades)
            b=btc[(btc.index>=w["test_start"])&(btc.index<w["test_end"])]
            btc_ret=float(b.iloc[-1]/b.iloc[0]-1) if len(b)>1 else 0.0
            regime="bull" if btc_ret>0.20 else "bear" if btc_ret<-0.20 else "sideways"
            tm=trade_metrics(test_trades)
            if family=="relstrength":
                tm.update(wr=None,pf=None,exp=None,avg_win=None,avg_loss=None)
            wrows.append(dict(train_start=str(w["train_start"]),train_end_exclusive=str(w["train_end"]),
                embargo_start=str(w["embargo_start"]),embargo_end_exclusive=str(w["embargo_end"]),
                test_start=str(w["test_start"]),test_end_exclusive=str(w["test_end"]),
                train_observations=int(len(train_matrix)),train_calendar_days=int(len(pd.date_range(w["train_start"],w["train_end"]-pd.Timedelta(days=1),freq="D"))),test_observations=int(test_daily.notna().sum()),test_calendar_days=int(len(test_daily)),test_missing_days=int(test_daily.isna().sum()),test_coverage_ratio=float(test_daily.notna().mean()) if len(test_daily) else 0.0,
                selected=best,train_sharpe=sharpe(train_matrix[best]),
                test_ret=float((1+test_daily).prod()-1),test_sharpe=sharpe(test_daily),
                trades=tm["n"],wr=tm["wr"],pf=tm["pf"],btc_ret=btc_ret,regime=regime))
            regime_returns.setdefault(regime,[]).append((test_daily,test_trades))
        o=pd.concat(stitched).sort_index()
        valid_o=o[np.isfinite(o.to_numpy(dtype=float))]
        tm=trade_metrics(all_trades)
        if family=="relstrength":
            tm.update(wr=None,pf=None,exp=None,avg_win=None,avg_loss=None)
        z=dsr_z(valid_o.mean()/valid_o.std() if len(valid_o)>1 and valid_o.std()>0 else 0,
            len(valid_o),N,max(var_sr,1e-9),float(valid_o.skew()),float(valid_o.kurt()+3)) if len(valid_o)>1 else None
        pbo=pbo_cscv(span[ids].values)
        gates={"WR>0.5":bool(tm["wr"] is not None and tm["wr"]>0.5),
            "PF>1.4":bool(tm["pf"] is not None and tm["pf"]>1.4),
            "PBO<0.4":bool(pbo<0.4),"DSR_Z>1":bool(z is not None and z>1)}
        byreg={}
        for regime,items in regime_returns.items():
            rr=pd.concat([x[0] for x in items]).sort_index()
            tt=[t for x in items for t in x[1]]
            byreg[regime]=dict(windows=len(items),**window_metrics(rr,tt,family))
        overall=window_metrics(o,all_trades,family)
        data_integrity_gate=bool(overall["missing_days"]==0)
        overall.update(DSR_Z=z,PBO=pbo,GATES=gates,DATA_INTEGRITY_GATE=data_integrity_gate,
            PBO_COMMON_DAYS=int(len(span)),PBO_CALENDAR_DAYS=int(len(fixed)),
            PBO_COMMON_COVERAGE=common_coverage,
            PASS_ALL=all(gates.values()) and data_integrity_gate,
            windows_profitable=f"{sum(x['test_ret'] is not None and x['test_ret']>0 for x in wrows)}/{len(wrows)}")
        results[family]=dict(stitched=overall,by_regime=byreg,windows=wrows)
    return results

def clean(o):
    if isinstance(o,dict): return {k:clean(v) for k,v in o.items()}
    if isinstance(o,(list,tuple)): return [clean(v) for v in o]
    if isinstance(o,(float,np.floating)): return None if not math.isfinite(o) else float(o)
    if isinstance(o,(np.bool_,)): return bool(o)
    if isinstance(o,(np.integer,)): return int(o)
    return str(o) if isinstance(o,pd.Timestamp) else o

def main(d,out,cost_basis=None):
    D4,D1=load_proc(d); runners=names_and_runners(D4,D1); wins=windows()
    N=len(runners)
    selected_cost=resolve_cost_basis(cost_basis)
    if selected_cost is None:
        blocked=dict(status="BLOCKED_COST_BASIS_UNCONFIRMED",
            protocol=dict(train_months=TRAIN_M,test_months=TEST_M,step_months=STEP_M,
                embargo_days=EMBARGO_D,first_test=FIRST_TEST,wf_end=WF_END,n_windows=len(wins),
                known_contamination_start=KNOWN_CONTAMINATION_START,
                prospective_holdout_start=PROSPECTIVE_HOLDOUT_START,
                n_trials=N,costs="NOT_RUN: owner must select cost basis A, B or C before performance testing"),
            registry=[dict(id=i,name=r[0],family=r[1]) for i,r in enumerate(runners)],
            required_owner_decision={
                "A":"0.04% commission per side + 0.02% slippage per side (0.06% per side)",
                "B":"0.04% commission round-trip + 0.02% slippage round-trip (0.03% per side equivalent)",
                "C":"0.04% commission per side + 0.02% slippage round-trip (0.05% per side equivalent)"
            },
            holdout=dict(start=PROSPECTIVE_HOLDOUT_START,status="PROSPECTIVE_NOT_YET_ESTABLISHED",
                prior_oos_contamination_start=KNOWN_CONTAMINATION_START,excluded_from_replay=True))
        json.dump(clean(blocked),open(out,"w"),indent=1)
        print("BLOCKED: owner cost-basis decision required; no performance evaluation executed.")
        return
    lab.COST=float(selected_cost["per_side"])
    btc=D4["BTC"].close
    fams={"ichimoku":[i for i,r in enumerate(runners) if r[1]=="ichimoku"],
        "pullback":[i for i,r in enumerate(runners) if r[1]=="pullback"],
        "relstrength":[i for i,r in enumerate(runners) if r[1]=="relstrength"],
        "H4":[i for i,r in enumerate(runners) if r[1]=="H4"],
        "H5":[i for i,r in enumerate(runners) if r[1]=="H5"],
        "ALL38":list(range(N))}
    primary=evaluate(D4,D1,runners,fams,wins,btc,N,Path(out).parent/(Path(out).stem+f'_evidence_{str(cost_basis).upper()}'),str(cost_basis).upper())
    anypass=[f for f,v in primary.items() if v["stitched"]["PASS_ALL"]]
    result=dict(protocol=dict(train_months=TRAIN_M,test_months=TEST_M,step_months=STEP_M,
        embargo_days=EMBARGO_D,first_test=FIRST_TEST,wf_end=WF_END,n_windows=len(wins),
        costs=f"OWNER_SELECTED_{str(cost_basis).upper()}: {selected_cost['label']}; observed funding at 4h open; missing funding archives remain unavailable",
        known_contamination_start=KNOWN_CONTAMINATION_START,prospective_holdout_start=PROSPECTIVE_HOLDOUT_START,
        n_trials=N,regime_rule="window BTC return >+20% bull, <-20% bear, else sideways"),
        registry=[dict(id=i,name=r[0],family=r[1]) for i,r in enumerate(runners)],
        primary_with_funding=primary,
        holdout=dict(start=PROSPECTIVE_HOLDOUT_START,status="PROSPECTIVE_NOT_YET_ESTABLISHED",
            prior_oos_contamination_start=KNOWN_CONTAMINATION_START,
            excluded_from_replay=True,families_passing_wf=anypass))
    json.dump(clean(result),open(out,"w"),indent=1)
    print("N windows",len(wins),"N trials",N)
    for f,v in primary.items():
        print("FAMILY",f,v["stitched"])
        print("REGIMES",f,v["by_regime"])
        for row in v["windows"]:
            print("WINDOW",f,row)

if __name__=="__main__": main(sys.argv[1],sys.argv[2],sys.argv[3] if len(sys.argv)>3 else None)
