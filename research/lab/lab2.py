"""Round 2 (pre-registered BEFORE running; 14 new configs; total trials counted for DSR/PBO = 24 + 14 = 38).
H4 daily time-series momentum, long-only, BTC-regime gated (mechanism: trend persistence + cash in bear regime).
    long if close>EMA(e) and 20/60d return>0 and BTC close>EMA(200d); exit when close<EMA(e) or BTC regime off. e in {50,100,200}, lb in {20,60}. Falsified if OOS PF<=1.40 or DSR_Z<=1.
H5 Donchian breakout after volatility compression, long/short, 4h (mechanism: vol clustering/expansion). N in {20,55}, ATR stop in {2,3}, compression filter in {0,1}.
Not a reconstruction of LRT (mean reversion), NMT (narrative) or VTM (volume trigger): no volume/liquidity-reversion inputs.
"""
import sys, itertools, json, math, numpy as np, pandas as pd
sys.path.insert(0, __file__.rsplit("/",1)[0]); import lab
from lab import *
def h4(D4,D1,e,lb,fund=False,start_idx=1,end_idx=None,close_at_end=True):
    """Daily signal logic executed on 4h bars so funding is charged at settlement times."""
    btc=D1["BTC"].close
    reg=(btc>ema(btc.values,200)).values
    BR={}; T=[]
    for sym in SYMS:
        daily=D1[sym]; bars=D4[sym]
        c1=daily.close.values
        reg_s=pd.Series(reg,index=btc.index).reindex(daily.index).fillna(False).values
        mom=pd.Series(c1,index=daily.index).pct_change(lb).values
        pos1=np.where((c1>ema(c1,e))&(mom>0)&reg_s,1,0)
        # Daily close is known at 00:00 UTC next day; publish the new signal
        # at the final 4h bar's close (bar timestamp 20:00), then fill next open.
        updates=pd.Series(pos1,index=daily.index+pd.Timedelta(hours=20))
        pos4s=updates.reindex(bars.index).ffill().fillna(0)
        # Missing/incomplete daily candles invalidate the carried signal; fail closed until a complete day exists.
        valid_day=bars.index.normalize().isin(daily.index.normalize())
        pos4=np.where(valid_day,pos4s.values,0.0)
        o,h,l,c=[bars[x].values for x in ("open","high","low","close")]
        local_start,local_end=lab.bar_bounds(bars.index,start_idx,end_idx)
        br,tr=lab.run_pos(o,h,l,c,pos4,atr(h,l,c),None,None,
            bars["fund"].values if fund else None,local_start,local_end,close_at_end,bars.index)
        BR[sym]=pd.Series(br,bars.index)
        T += [(bars.index[a],bars.index[b],sg,r_,sym) for a,b,sg,r_ in tr]
    idx=D4["BTC"].index
    return pd.DataFrame(BR).reindex(idx).sum(axis=1,min_count=len(SYMS))/len(SYMS),T
def h5_signal(df,N,comp,atr_values=None):
    """Causal Donchian breakout signal used by H5; all thresholds are shifted one bar."""
    c=df.close.values; h=df.high.values; l=df.low.values
    a=lab.atr(h,l,c) if atr_values is None else np.asarray(atr_values,dtype=float)
    hi=pd.Series(h).rolling(N).max().shift(1).values
    lo=pd.Series(l).rolling(N).min().shift(1).values
    v=pd.Series(a/c)
    cp=(v.rolling(20).min()<0.8*v.rolling(180).median()).shift(1).fillna(False).values if comp else np.ones(len(c),bool)
    sig=np.where((c>hi)&cp,1.0,np.where((c<lo)&cp,-1.0,np.nan))
    return pd.Series(sig,index=df.index).ffill().fillna(0).values

def h5(D4,N,stp,comp,fund=False,start_idx=1,end_idx=None,close_at_end=True):
    BR={}; T=[]
    for s in SYMS:
        df=D4[s]; o,h,l,c=[df[x].values for x in ("open","high","low","close")]; a=atr(h,l,c)
        pos=h5_signal(df,N,comp,a)
        local_start,local_end=lab.bar_bounds(df.index,start_idx,end_idx)
        br,tr=lab.run_pos(o,h,l,c,pos,a,stp,None,df['fund'].values if fund else None,local_start,local_end,close_at_end,df.index); BR[s]=pd.Series(br,df.index); T+=[(df.index[a_],df.index[b_],sg,r,s) for a_,b_,sg,r in tr]
    return pd.DataFrame(BR).sum(axis=1,min_count=len(SYMS))/len(SYMS),T
def main(d,out):
    D4=lab.load(d,"4h"); D1=lab.load(d,"1d"); split=pd.Timestamp("2025-11-10"); R={}; names=[]
    for i,cfg in enumerate(lab.CFG): dr,T=lab.run_cfg(D4,cfg); R[len(R)]=((1+dr).resample("1D").prod(min_count=6)-1,T); names.append(str(cfg[:2]))
    for e,lb in itertools.product([50,100,200],[20,60]): dr,T=h4(D4,D1,e,lb); R[len(R)]=((1+dr).resample("1D").prod(min_count=6)-1,T); names.append(f"H4 ema{e} lb{lb}")
    for N,stp,cp in itertools.product([20,55],[2.0,3.0],[0,1]): dr,T=h5(D4,N,stp,cp); R[len(R)]=((1+dr).resample("1D").prod(min_count=6)-1,T); names.append(f"H5 N{N} stop{stp} comp{cp}")
    M=pd.DataFrame({i:R[i][0] for i in R}).replace([np.inf,-np.inf],np.nan).dropna(how="any"); IS=M[M.index<split]; OOS=M[M.index>=split]; N=len(R)
    var_sr=float(np.var([sharpe(OOS[i])/math.sqrt(365) for i in OOS.columns])); res=[]
    for fam,ids in [("H4",range(24,30)),("H5",range(30,38)),("ALL38",range(38))]:
        ids=list(ids); best=max(ids,key=lambda i:sharpe(IS[i])); o=OOS[best]; st=stats([t for t in R[best][1] if t[1]>=split])
        z=dsr_z(o.mean()/o.std() if o.std()>0 else 0,len(o),N,var_sr,float(o.skew()),float(o.kurt()+3)); pbo=pbo_cscv(M[ids].values)
        g={"WR>0.5":bool(st["wr"]>0.5),"PF>1.4":bool(st["pf"]>1.4),"PBO<0.4":bool(pbo<0.4),"DSR_Z>1":bool(z>1)}
        res.append(dict(family=fam,selected=names[best],IS_sharpe=sharpe(IS[best]),OOS_sharpe=sharpe(o),OOS_ret=float((1+o).prod()-1),OOS_mdd=mdd(o),OOS_trades=st["n"],OOS_WR=st["wr"],OOS_PF=st["pf"],DSR_Z=z,PBO=pbo,GATES=g,PASS_ALL=all(g.values())))
    per=[{"cfg":names[i],"IS_sharpe":sharpe(IS[i]),"OOS_sharpe":sharpe(OOS[i]),**{("OOS_"+k):v for k,v in stats([t for t in R[i][1] if t[1]>=split]).items()}} for i in range(24,38)]
    json.dump({"n_trials":N,"results":res,"per_config_OOS":per},open(out,"w"),indent=1,default=str)
    for r in res: print({k:(round(v,3) if isinstance(v,float) else v) for k,v in r.items()})
    for p in per: print(p["cfg"],round(p["IS_sharpe"],2),round(p["OOS_sharpe"],2),p["OOS_n"],round(p["OOS_wr"],3),round(p["OOS_pf"],3))
if __name__=="__main__": main(sys.argv[1],sys.argv[2])
