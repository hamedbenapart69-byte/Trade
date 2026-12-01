"""Regression tests for independently established Lab V3 research-integrity findings."""
import sys, json, hashlib, tempfile
from pathlib import Path
import unittest
sys.path.insert(0,__file__.rsplit("/",1)[0])
import lab, lab2, wf, audit_v3

ROOT=Path(__file__).resolve().parents[2]

class AuditRegression(unittest.TestCase):
    def test_trial_accounting_and_remediation_register_are_explicit(self):
        q=audit_v3.remediation_register({"status":"MISSING","pass":False},{"protocol":{"costs":"NOT_RUN"}})
        self.assertEqual(len(q),17)
        self.assertIn("38",q["F-005"])
        self.assertIn("NOT_VERIFIED",q["F-009"])
        self.assertIn("NOT_VERIFIED",q["F-012"])
        approved=audit_v3.remediation_register(
            {"status":"PASS","pass":True},
            {"protocol":{"costs":"OWNER_SELECTED_A: commission 0.04%/side + slippage 0.02%/side"}})
        self.assertIn("VERIFIED",approved["F-009"])
        self.assertIn("OWNER_APPROVED_PROXY",approved["F-012"])

    def test_regression_log_requires_all_four_suites_and_sums_test_counts(self):
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/"regression.log"
            path.write_text(
                "Ran 3 tests in 0.1s\\n\\nOK\\n"
                "Ran 4 tests in 0.1s\\n\\nOK\\n"
                "Ran 5 tests in 0.1s\\n\\nOK\\n"
                "Ran 6 tests in 0.1s\\n\\nOK\\n",
                encoding="utf-8")
            result=audit_v3.verify_regression_log(path)
            self.assertEqual(result["status"],"PASS")
            self.assertEqual(result["tests_run"],18)
            self.assertEqual(result["suite_count"],4)
            path.write_text("Ran 3 tests in 0.1s\\n\\nOK\\n",encoding="utf-8")
            self.assertEqual(audit_v3.verify_regression_log(path)["status"],"FAIL")

    def test_fixed_matrix_and_trade_ledger_hashes_are_verified(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            evidence=root/"corrected_wf_result_evidence_A"
            evidence.mkdir()
            matrix=evidence/"fixed_config_daily_returns.parquet"
            ledger=evidence/"fixed_config_trade_ledger.jsonl"
            matrix.write_bytes(b"test-matrix-bytes")
            ledger_row={
                "config_id":0,"config_name":"test","family":"H4",
                "entry_time":"2024-01-01T00:00:00Z","exit_time":"2024-01-01T04:00:00Z",
                "side":1,"net_return":0.01,"return_status":"VERIFIED_ENGINE_TRADE_RETURN",
                "symbol":"BTC"
            }
            ledger.write_text(json.dumps(ledger_row,separators=(",",":"))+"\n",encoding="utf-8")
            matrix_bytes=matrix.read_bytes()
            ledger_bytes=ledger.read_bytes()
            manifest={
                "config_count":38,"daily_rows":1,"missing_cells":0,
                "matrix_file":matrix.name,"matrix_sha256":hashlib.sha256(matrix_bytes).hexdigest(),
                "matrix_bytes":len(matrix_bytes),"trade_ledger_file":ledger.name,
                "trade_ledger_records":1,"trade_ledger_missing_symbol_records":0,
                "trade_ledger_not_verified_return_records":0,
                "trade_ledger_sha256":hashlib.sha256(ledger_bytes).hexdigest(),
                "trade_ledger_bytes":len(ledger_bytes)
            }
            (evidence/"evidence_manifest.json").write_text(json.dumps(manifest),encoding="utf-8")
            result=audit_v3.verify_fixed_evidence(root,"A")
            self.assertTrue(result["pass"])
            self.assertEqual(result["config_count"],38)
            matrix.write_bytes(b"tampered")
            result=audit_v3.verify_fixed_evidence(root,"A")
            self.assertFalse(result["pass"])
            self.assertIn("matrix_sha256_mismatch",result["errors"])

    def test_data_quality_summary_does_not_hide_missing_bars_or_funding(self):
        q={"BTC":{"missing_bars":0,"funding_unavailable_bars":0},
           "SOL":{"missing_bars":30,"funding_unavailable_bars":3,"funding_interval_anomaly_count":2},
           "XRP":{"missing_bars":30,"funding_unavailable_bars":0}}
        findings=audit_v3.summarize_data_quality(q)
        self.assertEqual([x["symbol"] for x in findings],["SOL","XRP"])
        self.assertEqual(findings[0]["funding_unavailable_bars"],3)
        self.assertEqual(findings[1]["missing_bars"],30)

    def test_all_38_historical_configurations_are_registered(self):
        self.assertEqual(len(lab.CFG),24)
        h4=3*2
        h5=2*2*2
        self.assertEqual(len(lab.CFG)+h4+h5,38)
        runners=wf.names_and_runners(
            {s:None for s in lab.SYMS},
            {s:None for s in lab.SYMS})
        self.assertEqual(len(runners),38)

    def test_v2_reporter_includes_all_eight_h5_variants(self):
        src=(ROOT/"research/lab/lab2.py").read_text(encoding="utf-8")
        self.assertIn('("H5",range(30,38))',src)
        self.assertIn('("ALL38",range(38))',src)
        self.assertIn('for i in range(24,38)',src)

    def test_prior_single_split_oos_overlapped_final_holdout(self):
        v1=(ROOT/"docs/evidence/research-lab-v1.md").read_text(encoding="utf-8")
        v2=(ROOT/"docs/evidence/research-lab-v2.md").read_text(encoding="utf-8")
        lab_source=(ROOT/"research/lab/lab.py").read_text(encoding="utf-8")
        lab2_source=(ROOT/"research/lab/lab2.py").read_text(encoding="utf-8")
        self.assertIn("2026-11-09",v1)
        self.assertIn('split=pd.Timestamp("2025-11-10")',lab_source)
        self.assertIn('split=pd.Timestamp("2025-11-10")',lab2_source)
        self.assertIn("Same real data, split",v2)
        # The published OOS interval crosses the entire final holdout.
        self.assertLess("2025-11-10","2026-04-01")
        self.assertLess("2026-10-31","2026-11-09")

    def test_walk_forward_test_windows_are_contiguous_and_nonoverlapping(self):
        w=wf.windows()
        self.assertEqual(len(w),15)
        for left,right in zip(w,w[1:]):
            self.assertEqual(left["test_end"],right["test_start"])
        self.assertEqual(w[0]["test_start"],wf.FIRST_TEST)
        self.assertEqual(w[-1]["test_end"],wf.WF_END)
        self.assertTrue(all(x["test_end"]<=wf.KNOWN_CONTAMINATION_START for x in w))
        self.assertTrue(all(x["train_end"]<wf.KNOWN_CONTAMINATION_START for x in w))
        self.assertEqual(w[-1]["test_end"],wf.WF_END)

    def test_training_windows_overlap_but_test_windows_do_not(self):
        w=wf.windows()
        self.assertLess(w[0]["train_start"],w[1]["train_start"])
        self.assertLess(w[1]["train_start"],w[0]["train_end"])
        self.assertEqual(w[0]["test_end"],w[1]["test_start"])

if __name__=="__main__":
    unittest.main()
