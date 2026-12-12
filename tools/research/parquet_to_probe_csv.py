import sys,glob,os,hashlib,json
import pandas as pd
src,dst=sys.argv[1],sys.argv[2]
man={}
for f in sorted(glob.glob(src+'/*_4h.parquet')):
    sym=os.path.basename(f).split('_')[0]
    df=pd.read_parquet(f)
    df=df.reset_index()
    t=df.columns[0]
    ts=pd.to_datetime(df[t]); 
    ms=(ts.astype('int64')//(10**6 if str(ts.dtype).endswith('[ms]') else 1)) if False else (ts.dt.tz_localize(None) if ts.dt.tz is not None else ts).astype('datetime64[ms]').astype('int64')
    out=pd.DataFrame({'open_ms':ms,'open':df['open'],'high':df['high'],'low':df['low'],'close':df['close'],'volume':df['volume'],'fund':df['fund'].fillna(0.0),'taker_buy_base':df['taker_buy_base']})
    p=f'{dst}/{sym}.csv'; out.to_csv(p,index=False,float_format='%.10g')
    man[sym]={'rows':len(out),'first_ms':int(ms.iloc[0]),'last_ms':int(ms.iloc[-1]),'src_parquet_sha256':hashlib.sha256(open(f,'rb').read()).hexdigest(),'csv_sha256':hashlib.sha256(open(p,'rb').read()).hexdigest()}
json.dump(man,open(dst+'/manifest.json','w'),indent=1); print(json.dumps({k:v['rows'] for k,v in man.items()}))
