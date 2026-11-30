import unittest

from research.lab.derivatives import (
    _parse_funding,
    _parse_open_interest,
    derivatives_quality_report,
)
from research.lab.preregistration import UNIVERSE


class DerivativesExpansionTests(unittest.TestCase):
    def test_funding_parser_preserves_realized_and_predicted_rates(self):
        rows = [
            {
                "fundingTime": "1796000000000",
                "fundingRate": "0.0001",
                "realizedRate": "0.00009",
                "nextFundingTime": "1796028800000",
                "formulaType": "withRate",
                "method": "current_period",
            },
            {"fundingTime": "bad", "fundingRate": "0.1"},
        ]
        parsed = _parse_funding(rows, "BTC-USDT-SWAP")
        self.assertEqual(len(parsed), 1)
        self.assertEqual(parsed[0]["instrument_id"], "BTC-USDT-SWAP")
        self.assertEqual(parsed[0]["funding_rate"], 0.0001)
        self.assertEqual(parsed[0]["realized_rate"], 0.00009)
        self.assertEqual(parsed[0]["formula_type"], "withRate")

    def test_open_interest_parser_keeps_raw_units_and_optional_usd(self):
        parsed = _parse_open_interest(
            [
                ["1796000000000", "12345.0", "12.5", "1250000.0"],
                ["1796003600000", "12340.0", "12.4"],
                ["bad", "1", "1"],
                ["1796007200000", "-1", "1"],
            ],
            "BTC-USDT-SWAP",
        )
        self.assertEqual(len(parsed), 2)
        self.assertEqual(parsed[0]["oi_contracts"], 12345.0)
        self.assertEqual(parsed[0]["oi_base"], 12.5)
        self.assertEqual(parsed[0]["oi_usd"], 1250000.0)
        self.assertEqual(parsed[1]["oi_usd_status"], "UNAVAILABLE_NOT_DERIVED")

    def test_quality_requires_exact_nine_and_hourly_oi_coverage(self):
        start = (1_700_000_000_000 // 3_600_000) * 3_600_000
        end = start + 720 * 3_600_000
        instruments = {}
        for inst_id in UNIVERSE:
            funding = [
                {
                    "timestamp_ms": start + i * 8 * 3_600_000,
                    "instrument_id": inst_id,
                    "funding_rate": 0.0001,
                    "realized_rate": 0.00009,
                }
                for i in range(90)
            ]
            oi = [
                {
                    "timestamp_ms": start + i * 3_600_000,
                    "instrument_id": inst_id,
                    "oi_contracts": 1000.0 + i,
                    "oi_base": 1.0 + i / 1000.0,
                    "oi_usd": None,
                }
                for i in range(720)
            ]
            instruments[inst_id] = {"funding": funding, "open_interest_1h": oi}
        dataset = {
            "artifact_type": "cfss_research_derivatives_v1",
            "classification": "RESEARCH_ONLY",
            "provider": "OKX_PUBLIC_DERIVATIVES_DATA",
            "oi_period": "1H",
            "start_ms": start,
            "end_ms": end,
            "retrieved_at_utc": "fixture-only",
            "instruments": instruments,
        }
        report = derivatives_quality_report(dataset, now_ms=end + 2 * 3_600_000)
        self.assertEqual(report["status"], "PASS")
        self.assertEqual(report["instruments"][UNIVERSE[0]]["oi_coverage_pct"], 100.0)
        self.assertEqual(report["instruments"][UNIVERSE[0]]["funding_rows"], 90)
        self.assertEqual(
            report["instruments"][UNIVERSE[0]]["funding_coverage_status"],
            "NOT_RATE_EXPECTED_INTERVALS_REPORTED",
        )
        dataset["instruments"].pop(UNIVERSE[-1])
        self.assertEqual(derivatives_quality_report(dataset, now_ms=end + 2 * 3_600_000)["status"], "DEGRADED")


if __name__ == "__main__":
    unittest.main()
