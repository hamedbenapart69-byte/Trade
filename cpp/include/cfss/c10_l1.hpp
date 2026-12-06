#pragma once
// Maps L1 market-data (schema 1.0.0) onto C10 per-asset inputs. No engine is
// validated, so candidate_present is always false: this module can only
// produce NO_QUALIFIED_SETUP or MARKET_DATA_DEGRADED rows.
#include "cfss/c10_report.hpp"
#include <set>
#include <utility>
#include <optional>
#include <cmath>
#include <algorithm>

namespace cfss::c10 {

inline std::vector<std::string> universe_ids(const nlohmann::json& universe) {
    std::vector<std::string> ids;
    for (const auto& a : universe.at("assets")) ids.push_back(a.at("canonical_id").get<std::string>());
    return ids;
}

inline ReleaseGate gate_from_json(const nlohmann::json& g) {
    ReleaseGate r;  // default BLOCKED / disabled
    if (!g.is_object()) return r;
    const bool enabled = g.value("signals_enabled", false);
    const std::string status = g.value("status", std::string{"BLOCKED"});
    if (enabled && status == "OPEN") { r.signals_enabled = true; r.status = "OPEN"; }
    return r;
}

inline std::vector<AssetInput> inputs_from_l1(const nlohmann::json& universe,
                                                 const nlohmann::json& l1) {
    std::vector<AssetInput> out;
    const auto assets = universe.value("assets", nlohmann::json::array());
    const auto instruments = l1.value("instruments", nlohmann::json::array());

    for (const auto& a : assets) {
        AssetInput in;
        in.canonical_id = a.value("canonical_id", "");
        in.symbol = a.value("symbol", "");
        in.data_healthy = false;
        in.data_class = "UNAVAILABLE";
        in.coverage_ratio = 0.0;
        in.provider = "NONE";
        in.candidate_present = false;
        in.direction = "NONE";
        in.entry_ready = false;
        in.risk_passed = false;
        in.risk_reason = "NO_VALIDATED_STRATEGY";

        const std::string base = a.value("base_symbol", "");
        const std::string quote = a.value("quote_symbol", "");
        if (in.canonical_id.empty() || in.symbol.empty() || base.empty() || quote.empty()) {
            out.push_back(std::move(in));
            continue;
        }

        const std::string expected_unified_symbol = base + "/" + quote + ":" + quote;
        std::vector<const nlohmann::json*> matches;
        for (const auto& item : instruments) {
            if (item.value("base", "") == base &&
                item.value("quote", "") == quote &&
                item.value("settle", "") == quote &&
                item.value("contract_type", "") == "linear_perpetual" &&
                item.value("timeframe", "") == "1h" &&
                item.value("unified_symbol", "") == expected_unified_symbol) {
                matches.push_back(&item);
            }
        }

        // Zero or multiple exact matches are ambiguous/unavailable; never select the first row.
        if (matches.size() != 1) {
            out.push_back(std::move(in));
            continue;
        }

        const auto& item = *matches.front();
        const auto availability = item.value("availability", nlohmann::json::object());
        const auto coverage = item.value("coverage", nlohmann::json::object());
        const auto routes = item.value("field_routing", nlohmann::json::array());

        const bool all_available =
            availability.value("ohlcv", "") == "AVAILABLE" &&
            availability.value("funding", "") == "AVAILABLE" &&
            availability.value("open_interest", "") == "AVAILABLE";
        const bool fresh =
            coverage.value("funding_freshness_status", "") == "FRESH" &&
            coverage.value("open_interest_freshness_status", "") == "FRESH";

        const auto ratio = [](const nlohmann::json& object, const char* key,
                              double denominator, bool percentage) -> std::optional<double> {
            const auto it = object.find(key);
            if (it == object.end() || !it->is_number()) return std::nullopt;
            const double raw = it->get<double>();
            if (!std::isfinite(raw) || raw < 0.0 || denominator <= 0.0) return std::nullopt;
            return std::clamp(percentage ? raw / 100.0 : raw / denominator, 0.0, 1.0);
        };

        const auto ohlcv_ratio = ratio(coverage, "ohlcv_coverage_pct", 100.0, true);
        const auto funding_ratio = ratio(coverage, "funding_coverage_days", 30.0, false);
        const auto oi_ratio = ratio(coverage, "open_interest_coverage_days", 30.0, false);
        const bool coverage_valid = ohlcv_ratio.has_value() &&
                                    funding_ratio.has_value() &&
                                    oi_ratio.has_value();
        if (coverage_valid) {
            in.coverage_ratio = std::min({*ohlcv_ratio, *funding_ratio, *oi_ratio});
        }

        const std::set<std::string> required_fields{
            "perpetual_ohlcv", "funding_rate", "open_interest"
        };
        std::set<std::string> observed_fields;
        std::set<std::string> selected_providers;
        bool routes_valid = routes.is_array() && routes.size() == required_fields.size();
        if (routes_valid) {
            for (const auto& route : routes) {
                const std::string field = route.value("field", "");
                const std::string status = route.value("status", "");
                const std::string provider = route.value("selected_provider_id", "");
                if (!required_fields.contains(field) ||
                    !observed_fields.insert(field).second ||
                    status != "ROUTED" || provider.empty()) {
                    routes_valid = false;
                    break;
                }
                selected_providers.insert(provider);
            }
        }
        routes_valid = routes_valid && observed_fields == required_fields;

        in.data_healthy = all_available && fresh && coverage_valid && routes_valid;
        in.data_class = in.data_healthy ? "REAL" : "UNAVAILABLE";
        if (routes_valid && !selected_providers.empty()) {
            in.provider = selected_providers.size() == 1 ? *selected_providers.begin() : "MIXED";
        }
        out.push_back(std::move(in));
    }
    return out;
}

} // namespace cfss::c10
