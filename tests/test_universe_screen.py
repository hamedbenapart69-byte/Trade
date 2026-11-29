import unittest

from research.universe_screen import is_compatible_public_derivative, market_federation_from_l1


class MarketFederationArtifactTests(unittest.TestCase):
    def test_reads_nested_market_reference_federation(self):
        expected = {"status": "PROVIDER_DISCOVERY_PARTIAL", "matched_asset_count": 0}
        l1 = {"market_reference": {"provider_federation": expected}}
        self.assertEqual(market_federation_from_l1(l1), expected)

    def test_does_not_treat_legacy_reference_status_as_federation(self):
        l1 = {"market_reference": {"provider_federation_status": "INCOMPLETE"}}
        self.assertEqual(market_federation_from_l1(l1), {})


class DerivativeIdentityTests(unittest.TestCase):
    def base_instrument(self, provider_id="okx"):
        return {
            "instrument_id": "AVAX-USDT-SWAP",
            "base": "AVAX",
            "quote": "USDT",
            "settle": "USDT",
            "contract_type": "linear_perpetual",
            "provider_id": provider_id,
            "availability": {
                "ohlcv": "AVAILABLE",
                "funding": "AVAILABLE",
                "open_interest": "PARTIAL",
            },
        }

    def test_accepts_linear_usdt_swap_even_when_one_data_field_is_partial(self):
        self.assertTrue(
            is_compatible_public_derivative(self.base_instrument("kucoin"))
        )

    def test_accepts_any_attributed_venue_without_hard_locking_to_okx(self):
        self.assertTrue(
            is_compatible_public_derivative(self.base_instrument("binance_vision"))
        )

    def test_rejects_wrong_instrument_identity(self):
        item = self.base_instrument()
        item["instrument_id"] = "BTC-USDT-SWAP"
        self.assertFalse(is_compatible_public_derivative(item))

    def test_rejects_wrong_base_asset(self):
        item = self.base_instrument()
        item["base"] = "BTC"
        self.assertFalse(is_compatible_public_derivative(item))

    def test_rejects_non_usdt_quote(self):
        item = self.base_instrument()
        item["quote"] = "USD"
        self.assertFalse(is_compatible_public_derivative(item))

    def test_rejects_non_usdt_settlement(self):
        item = self.base_instrument()
        item["settle"] = "USDC"
        self.assertFalse(is_compatible_public_derivative(item))

    def test_rejects_inverse_contract(self):
        item = self.base_instrument()
        item["contract_type"] = "inverse_perpetual"
        self.assertFalse(is_compatible_public_derivative(item))

    def test_rejects_missing_provider_provenance(self):
        item = self.base_instrument()
        item["provider_id"] = ""
        self.assertFalse(is_compatible_public_derivative(item))


if __name__ == "__main__":
    unittest.main()
