import json, tempfile, unittest
from pathlib import Path
import pandas as pd
from research.lab.preregistration import create_registration, load_registration
from research.lab.data import quality_report
from research.lab.signals import ichimoku
from research.lab.backtest import evaluate

class ResearchLabTests(unittest.TestCase):
 def test_preregistration_is_immutable_and_hash_checked(self):
  with tempfile.TemporaryDirectory() as td:
   p=Path(td)/"pre.json"; doc=create_registration(p)
   self.assertEqual(load_registration(p)["spec_sha256"],doc["spec_sha256"])
   with self.assertRaises(FileExistsError): create_registration(p)
   changed=json.loads(p.read_text()); changed["parameters"]["tenkan"]=8; p.write_text(json.dumps(changed))
   with self.assertRaises(ValueError): load_registration(p)
 def test_quality_rejects_duplicate_and_invalid_candles(self):
  rows=[]
  for i in range(24*100):
   px=100+i*.01; rows.append({"timestamp_ms":i*3600000,"open":px,"high":px+1,"low":px-1,"close":px+.1,"volume_quote_usdt":1000,"confirmed":True})
  doc={"start_ms":0,"end_ms":24*100*3600000,"instruments":{"BTC-USDT-SWAP":rows}}
  self.assertEqual(quality_report(doc,now_ms=doc["end_ms"])["status"],"PASS")
  doc["instruments"]["BTC-USDT-SWAP"].append(rows[-1])
  self.assertEqual(quality_report(doc,now_ms=doc["end_ms"])["status"],"DEGRADED")
 def test_ichimoku_cloud_uses_only_lagged_values(self):
  n=200; close=pd.Series(range(100,100+n),dtype=float)
  frame=pd.DataFrame({"timestamp_ms":[i*3600000 for i in range(n)],"open":close,"high":close+1,"low":close-1,"close":close,"volume_quote_usdt":1000})
  out=ichimoku(frame)
  self.assertAlmostEqual(out.senkou_a_visible.iloc[80],(out.tenkan.iloc[54]+out.kijun.iloc[54])/2)
 def test_backtest_is_explicitly_research_only_and_costed(self):
  d=pd.DataFrame({"timestamp_ms":[1,2,3],"open":[100,100,100],"close":[101,99,102],"signal":[1,-1,0]})
  result=evaluate({"BTC-USDT-SWAP":d})
  self.assertEqual(result["classification"],"RESEARCH_ONLY")
  self.assertEqual(result["trade_count"],2)
  self.assertEqual(result["funding_status"],"UNAVAILABLE_NOT_INCLUDED")
if __name__=="__main__": unittest.main()
