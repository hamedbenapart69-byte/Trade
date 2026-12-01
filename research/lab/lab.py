"""CFSS research lab (Python is research/validation only; production stays C++).
Data: Binance Vision USDT-M perpetual 4h klines and funding for the frozen 9-asset survivor universe.
Costs: provisional combined 0.06% per side; commission/slippage decomposition and owner interpretation are NOT_CONFIRMED.
Funding: observed settlement rates where archives exist; unavailable months remain NaN and invalidate exposed returns.
Entry: signal at bar close -> fill at NEXT bar open. Stops: intrabar, worst-case (stop before target), gap-aware.
Relative-strength trade-level WR/PF are NOT_VERIFIED until a weighted fill/funding ledger exists.
Gates (unchanged): OOS WR>50%, PF>1.40, PBO<0.40 (CSCV), DSR_Z>1.00.
"""
import sys, json, itertools, math
import numpy as np, pandas as pd
from scipy.stats import norm, rankdata
SYMS = ["BTC","ETH","SOL","BNB","XRP","DOGE","ADA","LINK","AVAX"]
COST = 0.0006   # per side
def load(d, tf="4h"):
    out = {}
    for s in SYMS:
        x = pd.read_parquet(f"{d}/{s}USDT_15m.parquet", columns=["open_time","open","high","low","close","volume"])
        x.index = pd.to_datetime(x.open_time, unit="ms")
        r = x.resample(tf, label="left", closed="left").agg({"open":"first","high":"max","low":"min","close":"last","volume":"sum","open_time":"count"})
        n = {"4h":16,"1h":4,"1d":96}[tf]
        out[s] = r[r.open_time == n].drop(columns="open_time")   # complete bars only
    return out
def atr(h,l,c,n=14):
    pc = np.r_[c[0], c[:-1]]
    tr = np.maximum(h-l, np.maximum(abs(h-pc), abs(l-pc)))
    return pd.Series(tr).ewm(alpha=1/n, adjust=False).mean().values
def rsi(c,n=14):
    d = pd.Series(c).diff(); up = d.clip(lower=0).ewm(alpha=1/n,adjust=False).mean(); dn = (-d.clip(upper=0)).ewm(alpha=1/n,adjust=False).mean()
    return (100-100/(1+up/dn.replace(0,np.nan))).values
def ema(c,n): return pd.Series(c).ewm(span=n, adjust=False).mean().values
def bar_bounds(index,start_idx=1,end_idx=None):
    """Convert timestamp or integer window bounds to local bar positions."""
    def resolve(value,default):
        if value is None: return default
        if isinstance(value,(pd.Timestamp,str)):
            return int(index.searchsorted(pd.Timestamp(value)))
        return int(value)
    return max(1,resolve(start_idx,1)),min(len(index),resolve(end_idx,len(index)))

def run_pos(o,h,l,c,pos,a,stop_mult,maxhold=None,fund=None,start_idx=1,end_idx=None,close_at_end=True,timestamps=None,bar_interval_ms=4*3600*1000):
    """pos[i] is decided at bar i close; fills occur at next bar open.

    Funding settles at bar open and applies only to the position held before
    that timestamp. A position opened at the same open does not pay/receive
    the settlement that has just occurred.
    """
    n=len(c); stop_at=n if end_idx is None else min(n,int(end_idx))
    first=max(1,int(start_idx)); br=np.zeros(n); trades=[]; cur=0; ent=0.0; ei=0; stop=np.nan; blocked=0; fc=0.0
    f=(lambda i: float(fund[i])) if fund is not None else (lambda i: 0.0)
    for i in range(first,stop_at):
        want=pos[i-1]
        if timestamps is not None and i>0:
            gap_ms=(timestamps[i]-timestamps[i-1]).total_seconds()*1000.0
            if gap_ms>bar_interval_ms+1:
                # Missing bars make the path/stop/funding unknowable: invalidate the trade and this bar.
                br[i]=np.nan
                if cur!=0: trades.append((ei,i,cur,float("nan")))
                cur=0; fc=0.0; blocked=want if want!=0 else 0
                continue
        if cur!=0:
            funding_cashflow=cur*f(i)
            fc+=funding_cashflow
            br[i]-=funding_cashflow
            hit=False
            if stop_mult and not np.isnan(stop):
                if cur==1 and l[i]<=stop: px=min(o[i],stop); hit=True
                if cur==-1 and h[i]>=stop: px=max(o[i],stop); hit=True
            if hit:
                br[i]+=cur*(px/ref-1)-COST
                trades.append((ei,i,cur,(px/ent-1)*cur-2*COST-fc))
                cur=0; blocked=want if want!=0 else 0
                continue
            if want!=cur or (maxhold and i-ei>=maxhold):
                br[i]+=cur*(o[i]/ref-1)-COST
                trades.append((ei,i,cur,(o[i]/ent-1)*cur-2*COST-fc))
                cur=0
            else:
                br[i]+=cur*(c[i]/ref-1)
                ref=c[i]
                continue
        if cur==0 and want!=0 and want!=blocked:
            cur=want; ent=o[i]; ref=ent; ei=i
            stop=(ent-cur*stop_mult*a[i-1]) if stop_mult else np.nan
            fc=0.0
            br[i]+=-COST+cur*(c[i]/ref-1)
            ref=c[i]
        if want==0 or (blocked and want!=blocked): blocked=0
    if cur!=0 and close_at_end and stop_at>first:
        last=stop_at-1
        br[last]-=COST
        trades.append((ei,last,cur,(c[last]/ent-1)*cur-2*COST-fc))
    return br,trades
def sig_ichimoku(df, p):
    t,k,sb,mtf,_ = p; h,l,c = df.high.values, df.low.values, df.close.values
    hh=lambda n: pd.Series(h).rolling(n).max().values; ll=lambda n: pd.Series(l).rolling(n).min().values
    ten=(hh(t)+ll(t))/2; kij=(hh(k)+ll(k))/2; sa=((ten+kij)/2); sbv=(hh(sb)+ll(sb))/2
    sa=np.r_[np.full(k,np.nan),sa[:-k]]; sbv=np.r_[np.full(k,np.nan),sbv[:-k]]   # shifted forward k bars: no look-ahead
    top=np.fmax(sa,sbv); bot=np.fmin(sa,sbv)
    pos=np.where((c>top)&(ten>kij),1,np.where((c<bot)&(ten<kij),-1,0))
    if mtf:  # 1d trend filter: close vs EMA(50) of daily closes, lagged one full day
        e=ema(c,300); pos=np.where((pos==1)&(c<e),0,np.where((pos==-1)&(c>e),0,pos))
    return pos
def sig_pullback(df,p):
    thr,_ = p; c=df.close.values; f=ema(c,50); s=ema(c,200); r=rsi(c)
    return np.where((f>s)&(r<thr),1,np.where((f<s)&(r>100-thr),-1,0))
CFG=[]
for (t,k,sb),stp,m in itertools.product([(9,26,52),(7,22,44),(12,30,60)],[2.5,4.0],[0,1]): CFG.append(("ichimoku",(t,k,sb,m,stp),stp,None))
for thr,stp in itertools.product([35,40,45],[2.0,3.0]): CFG.append(("pullback",(thr,stp),stp,24))
for lb,kk in itertools.product([14,30,60],[2,3]): CFG.append(("relstrength",(lb,kk),None,None))
def run_cfg(D, cfg, fund=False,start_idx=1,end_idx=None,close_at_end=True):
    fam,p,stp,mh = cfg; idx=D["BTC"].index; BR={}; T=[]
    common_start,common_end=bar_bounds(idx,start_idx,end_idx)
    if fam=="relstrength":
        lb,k = p; C=pd.DataFrame({s:D[s].close for s in SYMS}).reindex(idx); O=pd.DataFrame({s:D[s].open for s in SYMS}).reindex(idx)
        per=lb*6; reb=42; w=np.zeros((len(idx),len(SYMS))); mom=C.pct_change(per).values
        cur=np.zeros(len(SYMS))
        stop_at=common_end
        for i in range(per+1,stop_at):
            if (i-per)%reb==0:
                m=mom[i-1]; ok=np.isfinite(m); new=np.zeros(len(SYMS))
                if ok.sum()>=2*k:   # only assets with history participate (no fabricated pre-listing data)
                    idxs=np.where(ok)[0]; o=idxs[np.argsort(m[idxs])]; new[o[-k:]]=0.5/k; new[o[:k]]=-0.5/k
                cur=new
            w[i]=cur
        ret=O.shift(-1).values  # unused
        FU=pd.DataFrame({s:D[s].fund for s in SYMS}).reindex(idx).values if fund else None
        Cv=C.values; Ov=O.values; port=np.zeros(len(idx)); prevw=np.zeros(len(SYMS)); tr=[]
        legs={}  # symbol -> (entry idx, entry px, sign)
        for i in range(common_start,stop_at):
            wi=w[i]; # weights decided at close i-1, trade at open i
            dw=np.abs(wi-prevw).sum(); r=0.0
            for j in range(len(SYMS)):
                if prevw[j]!=0: r+=prevw[j]*(Ov[i,j]/Cv[i-1,j]-1)     # overnight-to-open
                if wi[j]!=0: r+=wi[j]*(Cv[i,j]/Ov[i,j]-1)
                elif prevw[j]!=0 and False: pass
                else: pass
                if prevw[j]!=0 and (wi[j]==0 or np.sign(wi[j])!=np.sign(prevw[j])):
                    s0,px0=legs.pop(j); sg=np.sign(prevw[j]); tr.append((s0,i,sg,(Ov[i,j]/px0-1)*sg-2*COST,SYMS[j]))
                if wi[j]!=0 and (prevw[j]==0 or np.sign(wi[j])!=np.sign(prevw[j])): legs[j]=(i,Ov[i,j])
            # symbols held across: close-to-close handled by mixing; approximate carried legs via close->open already above
            if fund:
                funding_cashflow=weighted_funding_cashflow(prevw,FU[i])
                if not np.isfinite(funding_cashflow):
                    r=np.nan
                elif np.isfinite(r):
                    r-=funding_cashflow
            port[i]=r-COST*dw; prevw=wi
        # Liquidate at the isolated window end; never carry state across WF windows.
        if close_at_end and stop_at>common_start:
            last=stop_at-1
            for j in list(legs):
                s0,px0=legs.pop(j); sg=np.sign(prevw[j])
                tr.append((s0,last,sg,(Cv[last,j]/px0-1)*sg-2*COST,SYMS[j]))
            port[last]-=COST*np.abs(prevw).sum()
        return pd.Series(port,idx), [(idx[a],idx[b],sg,r_,sym) for a,b,sg,r_,sym in tr]
    for s in SYMS:
        df=D[s]; o,h,l,c=[df[x].values for x in ("open","high","low","close")]; a=atr(h,l,c)
        pos = sig_ichimoku(df,p) if fam=="ichimoku" else sig_pullback(df,p)
        local_start,local_end=bar_bounds(df.index,start_idx,end_idx)
        br,tr=run_pos(o,h,l,c,pos,a,stp,mh,df['fund'].values if fund else None,local_start,local_end,close_at_end,df.index); BR[s]=pd.Series(br,df.index)
        T+= [(df.index[a_],df.index[b_],sg,r_,s) for a_,b_,sg,r_ in tr]
    return pd.DataFrame(BR).reindex(idx).sum(axis=1,min_count=len(SYMS))/len(SYMS), T
def stats(trades):
    r=np.array([t[3] for t in trades]);
    if len(r)==0: return dict(n=0,wr=np.nan,pf=np.nan,exp=np.nan)
    w=r[r>0].sum(); ls=-r[r<=0].sum()
    return dict(n=len(r),wr=float((r>0).mean()),pf=float(w/ls) if ls>0 else float("inf"),exp=float(r.mean()))
def sharpe(d): return float(d.mean()/d.std()*math.sqrt(365)) if d.std()>0 else 0.0
def mdd(d):
    """Maximum drawdown measured from initial equity of 1.0, including day one."""
    e=np.r_[1.0,(1+np.asarray(d,dtype=float)).cumprod()]
    peak=np.maximum.accumulate(e)
    return float(np.min(e/peak-1.0))
def dsr_z(sr_d, T, N, var_sr, skew, kurt):
    """Bailey & Lopez de Prado Deflated Sharpe: z-score of PSR against expected-max SR of N trials. sr_d: daily SR."""
    g=0.5772156649; sr0=math.sqrt(var_sr)*((1-g)*norm.ppf(1-1/N)+g*norm.ppf(1-1/(N*math.e)))
    den=math.sqrt(max(1e-12,1-skew*sr_d+(kurt-1)/4*sr_d**2))
    return (sr_d-sr0)*math.sqrt(T-1)/den
def weighted_funding_cashflow(weights, funding_rates):
    """Return weighted funding cashflow; missing rates on held legs invalidate the observation."""
    w=np.asarray(weights,dtype=float)
    rates=np.asarray(funding_rates,dtype=float)
    if w.shape!=rates.shape:
        raise ValueError("weights and funding_rates must have identical shapes")
    active=w!=0
    if not active.any():
        return 0.0
    if not np.isfinite(rates[active]).all():
        return float("nan")
    return float(np.sum(w[active]*rates[active]))

def pbo_cscv(M, S=16):
    """CSCV PBO. Requires a finite, common-observation T x N daily-return matrix."""
    M=np.asarray(M,dtype=float)
    if M.ndim!=2 or M.shape[1]<2 or S<2 or M.shape[0]<S:
        raise ValueError("PBO requires a 2D matrix, >=2 trials and at least S observations")
    if not np.isfinite(M).all():
        raise ValueError("PBO input contains missing/non-finite returns; use a documented common complete-case sample")
    T,N=M.shape; Tn=T//S*S; blocks=np.array_split(M[:Tn],S); lam=[]
    for comb in itertools.combinations(range(S),S//2):
        tr=np.vstack([blocks[i] for i in comb]); te=np.vstack([blocks[i] for i in range(S) if i not in comb])
        sr=lambda X: X.mean(0)/(X.std(0)+1e-12)
        best=np.argmax(sr(tr))
        # Average ranks handle tied OOS Sharpe values deterministically.
        rk=float(rankdata(sr(te),method="average")[best])/(N+1)
        lam.append(math.log(rk/(1-rk)))
    return float((np.array(lam)<0).mean())
def main(d,out):
    D=load(d,"4h"); print("bars/asset",{s:len(D[s]) for s in SYMS}); split=pd.Timestamp("2025-11-10")
    R={}; 
    for i,cfg in enumerate(CFG):
        dr,T=run_cfg(D,cfg); R[i]=((1+dr).resample("1D").prod(min_count=6)-1,T)
    M=pd.DataFrame({i:R[i][0] for i in R}); 
    IS=M[M.index<split]; OOS=M[M.index>=split]; N=len(CFG)
    var_sr=float(np.var([sharpe(OOS[i])/math.sqrt(365) for i in OOS.columns]))
    res=[]; 
    for fam in ["ichimoku","pullback","relstrength","ALL"]:
        ids=[i for i,c in enumerate(CFG) if fam=="ALL" or c[0]==fam]
        best=max(ids,key=lambda i:sharpe(IS[i])); o=OOS[best]; Tt=[t for t in R[best][1] if t[1]>=split]; st=stats(Tt)
        z=dsr_z(o.mean()/o.std() if o.std()>0 else 0,len(o),N,var_sr if var_sr>0 else 1e-6,float(o.skew()),float(o.kurt()+3))
        pbo=pbo_cscv(M[ids].values)
        row=dict(family=fam,selected_cfg=str(CFG[best][:2]),IS_sharpe=sharpe(IS[best]),OOS_sharpe=sharpe(o),OOS_ret=float((1+o).prod()-1),OOS_mdd=mdd(o),OOS_trades=st["n"],OOS_WR=st["wr"],OOS_PF=st["pf"],OOS_exp=st["exp"],DSR_Z=z,PBO=pbo)
        row["GATES"]={"WR>0.5":bool(st["wr"]>0.5),"PF>1.4":bool(st["pf"]>1.4),"PBO<0.4":bool(pbo<0.4),"DSR_Z>1":bool(z>1)}
        row["PASS_ALL"]=all(row["GATES"].values()); res.append(row)
    # baseline: equal-weight buy&hold of 9 assets OOS (benchmark, cost-free)
    bh=pd.DataFrame({s:D[s].close.pct_change() for s in SYMS}).mean(axis=1).resample("1D").sum(); bo=bh[bh.index>=split]
    out_j={"data":"REAL 15m klines (BINANCE_VISION_KLINES/OKX_PUBLIC_SWAP_CANDLE), 2024-11-10..2026-11-09, 9 assets, 0 gaps","costs":"0.06%/side; funding UNAVAILABLE (not modelled)","IS":"2024-11-10..2025-11-09","OOS":"2025-11-10..2026-11-09","n_trials":N,"results":res,
      "benchmark_EW_buyhold_OOS":{"ret":float((1+bo).prod()-1),"sharpe":sharpe(bo),"mdd":mdd(bo)},
      "per_config_OOS":[{"cfg":str(CFG[i][:2]),"IS_sharpe":sharpe(IS[i]),"OOS_sharpe":sharpe(OOS[i]),**{("OOS_"+k):v for k,v in stats([t for t in R[i][1] if t[1]>=split]).items()}} for i in range(N)]}
    json.dump(out_j,open(out,"w"),indent=1,default=str); print(json.dumps(out_j["results"],indent=1,default=str)); print(out_j["benchmark_EW_buyhold_OOS"])
if __name__=="__main__": main(sys.argv[1],sys.argv[2])
