import unittest

from research.lab.alternative_market import (
    SPOT_ARTIFACT_TYPE,
    SPOT_INSTRUMENTS,
    evaluate_spot_alternative,
    spot_quality_report,
    rsi_mean_reversion_state,
)
from research.lab.preregistration import UNIVERSE


HOUR_MS = 3_600_000


class AlternativeMarketTests(unittest.TestCase):
    def _spot_fixture(self):
        start = 1_700_006_400_000
        start -= start % HOUR_MS
        end = start + 24 * HOUR_MS
        instruments = {}
        for symbol in UNIVERSE:
            instruments[symbol] = [
                {
                    "timestamp_ms": start + index * HOUR_MS,
                    "open": 100.0,
                    "high": 101.0,
                    "low": 99.0,
                    "close": 100.5,
                    "volume_quote_usdt": 1000.0,
                    "confirmed": True,
                    "instrument_id": SPOT_INSTRUMENTS[symbol],
                }
                for index in range(24)
            ]
        return {
            "artifact_type": SPOT_ARTIFACT_TYPE,
            "classification": "RESEARCH_ONLY",
            "provider": "OKX_PUBLIC_SPOT_MARKET_DATA",
            "market_type": "SPOT",
            "venue": "OKX",
            "bar": "1H",
            "start_ms": start,
            "end_ms": end,
            "retrieved_at_utc": "2026-11-30T00:00:00+00:00",
            "instrument_mapping": SPOT_INSTRUMENTS,
            "instruments": instruments,
        }

    def test_spot_mapping_is_exactly_the_registered_nine_assets(self):
        self.assertEqual(set(SPOT_INSTRUMENTS), set(UNIVERSE))
        self.assertEqual(SPOT_INSTRUMENTS["BTC-USDT-SWAP"], "BTC-USDT")
        self.assertEqual(len(SPOT_INSTRUMENTS), 9)

    def test_spot_quality_requires_exact_contract_and_valid_hourly_data(self):
        dataset = self._spot_fixture()
        report = spot_quality_report(dataset, now_ms=dataset["end_ms"])
        self.assertEqual(report["status"], "PASS")
        self.assertEqual(report["market_type"], "SPOT")
        self.assertEqual(len(report["instruments"]), 9)
        self.assertEqual(report["market_data_sha256"].__len__(), 64)

    def test_spot_quality_rejects_perpetual_or_wrong_market_scope(self):
        dataset = self._spot_fixture()
        dataset["market_type"] = "PERPETUAL"
        with self.assertRaisesRegex(ValueError, "spot_dataset_contract_mismatch"):
            spot_quality_report(dataset)

    def test_rsi_baseline_does_not_enter_when_one_bar_crosses_both_thresholds(self):
        import pandas as pd

        rsi = pd.Series([20.0, 80.0, 60.0, 20.0, 35.0, 72.0, 65.0])
        state = rsi_mean_reversion_state(rsi).tolist()
        self.assertEqual(state, [0, 0, 0, 0, 1, 0, 0])

    def test_alternative_market_rejects_unregistered_or_mismatched_window(self):
        spot = self._spot_fixture()
        perpetual = {
            "start_ms": spot["start_ms"],
            "end_ms": spot["end_ms"] + HOUR_MS,
            "instruments": {symbol: [] for symbol in UNIVERSE},
        }
        registration = {"registration_id": "innovation-alternative-market-v1"}
        with self.assertRaisesRegex(ValueError, "spot_perpetual_window_mismatch"):
            evaluate_spot_alternative(
                perpetual, spot, registration,
                {"registration_id": "pbo-cscv-v1.1"},
            )


if __name__ == "__main__":
    unittest.main()
