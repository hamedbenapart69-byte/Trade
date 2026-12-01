"""Regression tests for public futures provider response normalization and qualification."""
from __future__ import annotations

import unittest

from provider_discovery_probe import NOW_MS, rows_from, summarize


class ProviderDiscoveryProbeTests(unittest.TestCase):
    def test_bitget_candle_arrays_are_normalized_to_named_fields(self):
        payload = {
            "code": "00000",
            "data": [[NOW_MS - 60_000, "100", "102", "99", "101", "12", "1200"]],
        }
        rows = rows_from("bitget", "candles_1h", payload)
        self.assertEqual(rows[0]["timestamp"], NOW_MS - 60_000)
        self.assertEqual(rows[0]["open"], "100")
        result = summarize("bitget", {
            "endpoint": "bitget.candles_1h", "http_status": 200,
            "transport": "OK", "payload": payload,
        }, ["timestamp", "open", "high", "low", "close", "base_volume"])
        self.assertTrue(result["api_success"])
        self.assertTrue(result["endpoint_usable"])
        self.assertEqual(result["freshness_status"], "FRESH")

    def test_hyperliquid_meta_contexts_are_joined_by_asset_index(self):
        payload = [
            {"universe": [{"name": "BTC"}, {"name": "ETH"}]},
            [
                {"funding": "0.0001", "openInterest": "10", "markPx": "100", "oraclePx": "99"},
                {"funding": "0.0002", "openInterest": "20", "markPx": "50", "oraclePx": "49"},
            ],
        ]
        rows = rows_from("hyperliquid", "meta_and_asset_contexts", payload)
        self.assertEqual(len(rows), 2)
        self.assertEqual(rows[0]["name"], "BTC")
        self.assertEqual(rows[0]["markPx"], "100")
        result = summarize("hyperliquid", {
            "endpoint": "hyperliquid.meta_and_asset_contexts",
            "http_status": 200, "transport": "OK", "payload": payload,
        }, ["funding", "openInterest", "markPx", "oraclePx"])
        self.assertTrue(result["schema_valid"])
        self.assertTrue(result["api_success"])

    def test_empty_success_envelope_is_not_a_usable_endpoint(self):
        payload = {"code": 0, "data": []}
        result = summarize("bingx", {
            "endpoint": "bingx.open_interest_current",
            "http_status": 200, "transport": "OK", "payload": payload,
        }, ["symbol", "openInterest"])
        self.assertTrue(result["transport_success"])
        self.assertTrue(result["envelope_success"])
        self.assertFalse(result["schema_valid"])
        self.assertFalse(result["api_success"])
        self.assertFalse(result["endpoint_usable"])

    def test_stale_funding_is_api_success_but_not_usable(self):
        old = NOW_MS - 20 * 60 * 60 * 1000
        payload = [{"t": old // 1000, "r": "0.0001"}]
        result = summarize("gate", {
            "endpoint": "gate.funding_30d",
            "http_status": 200, "transport": "OK", "payload": payload,
        }, ["t", "r"])
        self.assertTrue(result["api_success"])
        self.assertEqual(result["freshness_status"], "STALE")
        self.assertFalse(result["endpoint_usable"])

    def test_http_200_with_wrong_schema_is_not_api_success(self):
        payload = [{"t": NOW_MS // 1000, "o": "100", "h": "101", "l": "99"}]
        result = summarize("gate", {
            "endpoint": "gate.candles_1h",
            "http_status": 200, "transport": "OK", "payload": payload,
        }, ["t", "o", "h", "l", "c", "v"])
        self.assertTrue(result["transport_success"])
        self.assertFalse(result["schema_valid"])
        self.assertFalse(result["api_success"])

    def test_provider_error_envelope_is_not_api_success(self):
        payload = {"code": "40001", "msg": "invalid request", "data": []}
        result = summarize("bitget", {
            "endpoint": "bitget.funding_history",
            "http_status": 200, "transport": "OK", "payload": payload,
        }, ["symbol", "fundingRate", "fundingRateTimestamp"])
        self.assertFalse(result["envelope_success"])
        self.assertFalse(result["api_success"])


    def test_partial_30d_history_is_not_usable(self):
        rows = [
            {"t": (NOW_MS - 4 * 86_400_000) // 1000, "r": "0.0001"},
            {"t": (NOW_MS - 60_000) // 1000, "r": "0.0002"},
        ]
        result = summarize("gate", {
            "endpoint": "gate.funding_30d",
            "http_status": 200, "transport": "OK", "payload": rows,
        }, ["t", "r"])
        # 4 days is valid data, but it does not satisfy the 30-day contract.
        self.assertTrue(result["api_success"])
        self.assertEqual(result["coverage_status"], "PARTIAL")
        self.assertFalse(result["endpoint_usable"])

    def test_full_30d_history_satisfies_coverage_contract(self):
        rows = [
            {"t": (NOW_MS - 30 * 86_400_000) // 1000, "r": "0.0001"},
            {"t": (NOW_MS - 60_000) // 1000, "r": "0.0002"},
        ]
        result = summarize("gate", {
            "endpoint": "gate.funding_30d",
            "http_status": 200, "transport": "OK", "payload": rows,
        }, ["t", "r"])
        self.assertEqual(result["coverage_status"], "SUFFICIENT")
        self.assertTrue(result["endpoint_usable"])

    def test_transport_error_cannot_become_api_success(self):
        payload = [{"t": NOW_MS // 1000, "r": "0.0001"}]
        result = summarize("gate", {
            "endpoint": "gate.funding_30d",
            "http_status": None, "transport": "ERROR", "payload": payload,
        }, ["t", "r"])
        self.assertFalse(result["transport_success"])
        self.assertFalse(result["api_success"])


if __name__ == "__main__":
    unittest.main()
