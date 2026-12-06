#pragma once
// Maps L1 market-data (schema 1.0.0) onto C10 per-asset inputs. No engine is
// validated, so candidate_present is always false: this module can only
// produce NO_QUALIFIED_SETUP or MARKET_DATA_DEGRADED rows.
#include "cfss/c10_report.hpp"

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

inline std::vector<AssetInput> inputs_from_l1(const nlohmann::json& universe, const nlohmann::json& l1) {
    std::vector<AssetInput> out;
    for (const auto& a : universe.at("assets")) {
        AssetInput in;
        in.canonical_id = a.at("canonical_id").get<std::string>();
        in.symbol = a.at("symbol").get<std::string>();
        const auto base = a.at("base_symbol").get<std::string>();
        if (l1.is_object() && l1.contains("instruments") && l1.at("instruments").is_array()) {
            for (const auto& i : l1.at("instruments")) {
                if (i.value("base", std::string{}) != base) continue;
                const auto av = i.value("availability", nlohmann::json::object());
                const auto cv = i.value("coverage", nlohmann::json::object());
                const bool all_av = av.value("ohlcv", "") == "AVAILABLE" && av.value("funding", "") == "AVAILABLE" &&
                                    av.value("open_interest", "") == "AVAILABLE";
                const bool fresh = cv.value("funding_freshness_status", "") == "LIVE" &&
                                   cv.value("open_interest_freshness_status", "") == "LIVE";
                in.data_healthy = all_av && fresh;
                in.data_class = av.value("ohlcv", "") == "AVAILABLE" ? "REAL" : "UNAVAILABLE";
                if (cv.contains("ohlcv_coverage_pct") && cv.at("ohlcv_coverage_pct").is_number())
                    in.coverage_ratio = cv.at("ohlcv_coverage_pct").get<double>() / 100.0;
                in.provider = i.value("provider_id", std::string{"NONE"});
                break;   // first match; ambiguity handled by validator via coverage/health
            }
        }
        out.push_back(in);
    }
    return out;
}

} // namespace cfss::c10
