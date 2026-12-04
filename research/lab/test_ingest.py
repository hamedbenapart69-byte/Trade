"""FIXTURE tests (synthetic CSV text; not market data) for parsing/validation logic of ingest_vision."""
import sys, io, unittest, pandas as pd
sys.path.insert(0,__file__.rsplit("/",1)[0]); import ingest_vision as iv
H=4*3600*1000
class T(unittest.TestCase):
    def test_us_timestamps_normalised(self): self.assertEqual(int(iv.norm_ts([1735689600000000])[0]),1735689600000)
    def test_months(self): self.assertEqual(iv.months("2020-11","2021-02"),["2020-11","2020-12","2021-01","2021-02"])
    def test_gap_and_dup_detected(self):
        t=[0,H,2*H,2*H,5*H]; k=pd.DataFrame({"open_time":t,"open":1.,"high":2.,"low":.5,"close":1.5,"volume":1.})
        _,q=iv.validate_klines(k); self.assertEqual((q["duplicates"],q["gap_events"],q["missing_bars"]),(1,1,2))
        self.assertEqual(q["gap_intervals"][0]["missing_bars"],2)
        self.assertEqual(q["gap_intervals"][0]["previous_open_time"],str(pd.to_datetime(2*H,unit="ms")))
    def test_ohlc_violation(self):
        k=pd.DataFrame({"open_time":[0,H],"open":1.,"high":[2.,.9],"low":.5,"close":1.5,"volume":1.}); self.assertEqual(iv.validate_klines(k)[1]["ohlc_violations"],1)
    def test_header_autodetect(self):
        import zipfile,tempfile,os; d=tempfile.mkdtemp(); p=os.path.join(d,"a.zip")
        with zipfile.ZipFile(p,"w") as z: z.writestr("a.csv","calc_time,funding_interval_hours,last_funding_rate\n1735689600000,8,0.0001\n")
        self.assertEqual(len(iv.read_zip_csv(p)),1)
if __name__=="__main__": unittest.main()
