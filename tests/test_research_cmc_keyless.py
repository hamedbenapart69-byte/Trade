import unittest

from research.lab.cmc_keyless import ASSET_IDS, evaluate_payload


class CmcKeylessEvaluationTests(unittest.TestCase):
    def _payload(self, *, updated="2026-11-30T12:00:00Z"):
        data = []
        for symbol, asset_id in ASSET_IDS.items():
            data.append({
                "id": int(asset_id),
                "symbol": symbol,
                "name": symbol,
                "quote": {"USD": {
                    "price": 100.0,
                    "market_cap": 1_000_000.0,
                    "volume_24h": 50_000.0,
                    "last_updated": updated,
                }},
            })
        for index in range(91):
            data.append({
                "id": 10000 + index,
                "symbol": f"OTHER{index}",
                "quote": {"USD": {"price": 1.0, "market_cap": 1.0, "volume_24h": 1.0, "last_updated": updated}},
            })
        return {"status": {"error_code": 0}, "data": data}

    def test_exact_nine_fresh_assets_pass_research_only(self):
        result = evaluate_payload(self._payload(), retrieved_at_ms=1796040000000)
        self.assertEqual(result["status"], "PASS_RESEARCH_ONLY")
        self.assertEqual(result["matched_asset_count"], 9)
        self.assertFalse(result["production_eligible"])
        self.assertFalse(result["stage2_credit"])
        self.assertFalse(result["raw_payload_stored"])
        self.assertFalse(result["market_values_stored"])

    def test_missing_asset_degrades(self):
        payload = self._payload()
        payload["data"] = [row for row in payload["data"] if row.get("symbol") != "AVAX"]
        result = evaluate_payload(payload, retrieved_at_ms=1796040000000)
        self.assertEqual(result["status"], "DEGRADED")
        self.assertEqual(result["matched_asset_count"], 8)
        self.assertEqual(len(result["missing_assets"]), 1)

    def test_duplicate_asset_degrades(self):
        payload = self._payload()
        payload["data"].append(dict(payload["data"][0]))
        result = evaluate_payload(payload, retrieved_at_ms=1796040000000)
        self.assertEqual(result["status"], "DEGRADED")
        self.assertEqual(result["duplicate_assets"], ["BTC"])

    def test_wrong_identity_is_not_accepted(self):
        payload = self._payload()
        payload["data"][0]["symbol"] = "ETH"
        result = evaluate_payload(payload, retrieved_at_ms=1796040000000)
        self.assertEqual(result["status"], "DEGRADED")
        self.assertTrue(result["identity_errors"])

    def test_stale_or_future_timestamp_degrades(self):
        payload = self._payload(updated="2026-11-30T11:00:00Z")
        result = evaluate_payload(payload, retrieved_at_ms=1796040000000)
        self.assertEqual(result["status"], "DEGRADED")

    def test_missing_required_quote_field_degrades(self):
        payload = self._payload()
        del payload["data"][0]["quote"]["USD"]["market_cap"]
        result = evaluate_payload(payload, retrieved_at_ms=1796040000000)
        self.assertEqual(result["status"], "DEGRADED")


if __name__ == "__main__":
    unittest.main()