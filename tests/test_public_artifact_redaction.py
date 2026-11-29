import unittest

from research.redact_public_artifacts import (
    assert_no_sensitive_fields,
    redact_history_csv,
    redact_l2_status,
    redact_signals_artifact,
)


def fixture(actionable=False):
    rows = []
    for symbol in ["BTC", "ETH", "SOL", "BNB", "XRP", "DOGE", "ADA", "LINK", "AVAX"]:
        rows.append({
            "instrument_id": f"{symbol}-USDT-SWAP",
            "symbol": f"{symbol}/USDT:USDT",
            "state": "BUY_NOW" if actionable and symbol == "BTC" else "MARKET_DATA_DEGRADED",
            "actionable": actionable and symbol == "BTC",
            "provider_id": "okx",
            "data_quality": "PARTIAL",
            "reason_code": "TEST",
            "confidence_status": "CALIBRATED",
            "latest_candle_timestamp_ms": 1795964400000,
            "entry": 100.0 if actionable and symbol == "BTC" else None,
            "stop_loss": 95.0 if actionable and symbol == "BTC" else None,
            "targets": [110.0, 120.0] if actionable and symbol == "BTC" else None,
            "direction": "LONG" if actionable and symbol == "BTC" else None,
            "hypothesis": "private hypothesis" if actionable and symbol == "BTC" else None,
            "falsification": "private falsification" if actionable and symbol == "BTC" else None,
            "signal_id": "private-signal-id" if actionable and symbol == "BTC" else None,
        })
    return {
        "artifact_type": "cfss_l2_status_v1",
        "created_at_epoch_ms": 1795969708338,
        "source_run_id": "test-run",
        "source_scan_id": "test-scan",
        "source_schema_version": "1.0.0",
        "instruments": rows,
    }


class PublicArtifactRedactionTests(unittest.TestCase):
    def test_non_actionable_rows_preserve_only_safe_status(self):
        public = redact_l2_status(fixture(False))
        self.assertEqual(len(public["instruments"]), 9)
        self.assertTrue(all(row["actionable"] is False for row in public["instruments"]))
        self.assertTrue(all(row["state"] == "MARKET_DATA_DEGRADED" for row in public["instruments"]))
        assert_no_sensitive_fields(public)

    def test_actionable_signal_is_redacted_for_public_branch(self):
        public = redact_l2_status(fixture(True))
        btc = next(row for row in public["instruments"] if row["symbol"].startswith("BTC/"))
        self.assertEqual(btc["state"], "PRIVATE_TELEGRAM_ONLY")
        self.assertFalse(btc["actionable"])
        self.assertNotIn("entry", btc)
        self.assertNotIn("stop_loss", btc)
        self.assertNotIn("targets", btc)
        self.assertNotIn("signal_id", btc)
        assert_no_sensitive_fields(public)

    def test_signals_artifact_never_publishes_actionable_payloads(self):
        source = {
            "run_id": "test-run",
            "scan_id": "scan-" + "a" * 64,
            "generated_at_utc": "2026-11-29T00:00:00Z",
            "report_status": "MARKET_DATA_DEGRADED",
            "signals": [{"symbol": "BTC", "entry": 100, "stop_loss": 95}],
            "status_report": fixture(True)["instruments"],
        }
        public = redact_signals_artifact(source)
        self.assertEqual(public["signal_count"], 0)
        self.assertEqual(public["signals"], [])
        btc = next(row for row in public["status_report"] if row["symbol"].startswith("BTC/"))
        self.assertEqual(btc["state"], "PRIVATE_TELEGRAM_ONLY")
        assert_no_sensitive_fields(public)

    def test_history_csv_redacts_actionable_state(self):
        header = "timestamp_utc,run_id,scan_id,instrument_id,symbol,state,reason_code,data_quality,confidence_status,actionable,latest_candle_timestamp_ms"
        rows = []
        for row in fixture(True)["instruments"]:
            rows.append(
                "2026-11-29T00:00:00Z,test-run,scan-" + "a" * 64 + "," +
                row["instrument_id"] + "," + row["symbol"] + "," + row["state"] + "," +
                row["reason_code"] + "," + row["data_quality"] + "," +
                row["confidence_status"] + "," + str(row["actionable"]).lower() + "," +
                str(row["latest_candle_timestamp_ms"])
            )
        public = redact_history_csv(header + "\\n" + "\\n".join(rows) + "\\n")
        self.assertIn("PRIVATE_TELEGRAM_ONLY", public)
        self.assertNotIn("BUY_NOW", public)
        self.assertIn(",false,", public)

    def test_duplicate_symbol_is_rejected(self):
        source = fixture(False)
        source["instruments"][1]["symbol"] = source["instruments"][0]["symbol"]
        with self.assertRaisesRegex(ValueError, "duplicate_symbol"):
            redact_l2_status(source)

    def test_missing_instrument_rows_are_rejected(self):
        source = fixture(False)
        source["instruments"].pop()
        with self.assertRaisesRegex(ValueError, "exactly_nine"):
            redact_l2_status(source)


if __name__ == "__main__":
    unittest.main()
