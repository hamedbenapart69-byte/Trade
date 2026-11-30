import json
import unittest
from pathlib import Path

from jsonschema import Draft202012Validator, FormatChecker

ROOT = Path(__file__).resolve().parents[1]
SCHEMA = json.loads((ROOT / "contracts" / "market-reference.v1.schema.json").read_text(encoding="utf-8"))
ASSETS = ["BTC", "ETH", "SOL", "BNB", "XRP", "DOGE", "ADA", "LINK", "AVAX"]

def partial_market_reference(provider_count: int = 0) -> dict:
    providers = []
    for index in range(provider_count):
        providers.append({
            "provider_id": f"test_provider_{index}", "status": "DISABLED_BY_POLICY",
            "license_status": "NOT_VERIFIED", "retrieved_at_utc": "2026-11-30T00:00:00Z",
            "http_status": 0, "error": "disabled_by_policy", "endpoint_used": "no_request_issued",
            "freshness_status": "UNAVAILABLE", "request_attempts": 0, "ticker_count": 0,
            "quota_budget": None, "production_eligible": False,
            "regional_eligibility_status": "UNVERIFIED", "eligibility_scope": "NOT_ENABLED",
        })
    candidates = [{
        "canonical_asset_id": f"cfss:asset:{symbol}", "canonical_symbol": symbol,
        "classification": "UNAVAILABLE", "matched_provider_pair": "NONE",
        "price_difference_bps": None, "price_deviation_status": "UNAVAILABLE",
    } for symbol in ASSETS]
    routes = [{
        "canonical_asset_id": f"cfss:asset:{symbol}", "canonical_symbol": symbol,
        "field": "price_usd", "market_scope": "SPOT_REFERENCE", "unit": "USD_PER_ASSET",
        "quote_currency": "USD", "eligible_provider_count": 0, "eligible_provider_ids": [],
        "route_status": "UNAVAILABLE", "independence_basis": "NOT_ESTABLISHED",
    } for symbol in ASSETS]
    return {
        "schema_version": "1.0.0", "artifact_type": "cfss_market_reference_v1",
        "generated_at_ms": 1795996800000, "overlapping_fields": ["price_usd"],
        "technical_status": "INCOMPLETE", "provider_federation_status": "PROVIDER_DISCOVERY_PARTIAL",
        "eligibility_status": "NOT_VERIFIED", "underlying_constituent_overlap_status": "NOT_VERIFIED",
        "price_deviation_calibration_status": "NOT_CALIBRATED", "providers": [],
        "futures_venue_eligibility": [{
            "provider_id": "bybit", "production_eligible": False, "terms_eligibility": "UNVERIFIED",
            "iran_eligibility": "UNVERIFIED", "operational_mode": "DISABLED",
            "network_status": "NOT_TESTED", "reason": "fixture only",
            "official_source": "https://example.com/provider-terms",
        }],
        "provider_federation": {
            "schema_version": "1.0.0", "status": "PROVIDER_DISCOVERY_PARTIAL",
            "generated_at_utc": "2026-11-30T00:00:00Z",
            "production_universe_status": "DISCOVERY_ONLY_NOT_FROZEN",
            "live_provider_count": 0, "production_eligible_fresh_provider_count": 0,
            "matched_asset_count": 0, "matched_price_route_count": 0, "required_asset_count": 9,
            "providers": providers, "candidate_seed": candidates, "capability_registry": [],
            "field_routes": routes, "attribution": "test fixture",
            "limitations": ["No provider is eligible in this fixture."],
        },
    }

class MarketReferenceSchemaTests(unittest.TestCase):
    def test_partial_zero_provider_artifact_is_valid(self):
        Draft202012Validator(SCHEMA, format_checker=FormatChecker()).validate(partial_market_reference(0))

    def test_dynamic_provider_count_and_ids_are_valid(self):
        artifact = partial_market_reference(7)
        Draft202012Validator(SCHEMA, format_checker=FormatChecker()).validate(artifact)
        ids = [p["provider_id"] for p in artifact["provider_federation"]["providers"]]
        self.assertEqual(len(ids), 7)
        self.assertEqual(len(set(ids)), 7)

    def test_schema_still_requires_nine_asset_routes(self):
        artifact = partial_market_reference(6)
        artifact["provider_federation"]["field_routes"].pop()
        errors = list(Draft202012Validator(SCHEMA).iter_errors(artifact))
        self.assertTrue(any("too short" in error.message for error in errors))

if __name__ == "__main__":
    unittest.main()
