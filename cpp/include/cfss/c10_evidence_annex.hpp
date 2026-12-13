#pragma once
// Read-only evidence annex (ADR: Analytical Core <-> C10 boundary).
// DEPENDENCY RULE: this header includes only std + nlohmann. It must never include
// c10_report.hpp, risk_gate*, telegram* or the analytical core implementation; it only
// handles already-produced JSON. The annex can never set a C10 state, `actionable`,
// a reason code, or a confidence status, and it never authorizes a trade.
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace cfss::c10_annex {

using json = nlohmann::json;

inline constexpr const char* kAnnexSchema = "cfss.c10_evidence_annex.v1";
inline constexpr const char* kCoreSchema = "cfss.analytical_core.v1";
inline constexpr std::size_t kProductionUniverseSize = 9U;

// Frozen literals: any other value makes the whole annex INVALID (it is dropped, never repaired).
inline std::vector<std::string> validate_analysis(const json& a) {
    std::vector<std::string> e;
    if (!a.is_object()) { e.push_back("ANALYSIS_NOT_OBJECT"); return e; }
    if (a.value("schema", "") != kCoreSchema) e.push_back("ANALYSIS_SCHEMA_MISMATCH");
    if (!a.contains("actionable") || !a["actionable"].is_boolean() || a["actionable"].get<bool>() != false)
        e.push_back("ANALYSIS_ACTIONABLE_NOT_FALSE");
    if (!a.contains("trade_execution_allowed") || !a["trade_execution_allowed"].is_boolean() ||
        a["trade_execution_allowed"].get<bool>() != false)
        e.push_back("ANALYSIS_TRADE_EXECUTION_NOT_FALSE");
    if (!a.contains("analytical_score") || !a["analytical_score"].is_null())
        e.push_back("ANALYSIS_SCORE_NOT_NULL");
    for (const char* k : {"calibration_status", "confidence_status"}) {
        if (!a.contains(k) || !a[k].is_string() || a[k].get<std::string>() != "NOT_CALIBRATED")
            e.push_back(std::string("ANALYSIS_") + k + "_NOT_NOT_CALIBRATED");
    }
    const std::string ds = a.value("data_status", "");
    if (ds != "OK" && ds != "INSUFFICIENT" && ds != "INVALID") e.push_back("ANALYSIS_DATA_STATUS_INVALID");
    return e;
}

inline json build_annex(const std::string& report_run_id,
                        const std::vector<std::string>& expected_ids,
                        const std::map<std::string, json>& analysis_by_id,
                        const std::string& timeframe) {
    json annex{{"schema", kAnnexSchema},
               {"report_run_id", report_run_id},
               {"per_asset", json::array()},
               {"actionable", false},
               {"calibration_status", "NOT_CALIBRATED"},
               {"analytical_score", nullptr},
               {"trade_execution_allowed", false},
               {"authorizes_trade", false}};
    for (const auto& id : expected_ids) {
        const auto it = analysis_by_id.find(id);
        if (it == analysis_by_id.end()) continue;  // missing asset -> validate_annex will reject
        annex["per_asset"].push_back({{"canonical_id", id},
                                      {"timeframe", timeframe},
                                      {"as_of_ms", it->second.value("analysis_timestamp_ms", std::int64_t{0})},
                                      {"data_status", it->second.value("data_status", "INVALID")},
                                      {"analysis", it->second}});
    }
    return annex;
}

inline std::vector<std::string> validate_annex(const json& annex,
                                               const std::vector<std::string>& expected_ids,
                                               const std::string& report_run_id) {
    std::vector<std::string> e;
    if (!annex.is_object()) { e.push_back("ANNEX_NOT_OBJECT"); return e; }
    if (annex.value("schema", "") != kAnnexSchema) e.push_back("ANNEX_SCHEMA_MISMATCH");
    if (annex.value("report_run_id", "") != report_run_id || report_run_id.empty()) e.push_back("ANNEX_RUN_ID_MISMATCH");
    for (const char* k : {"actionable", "trade_execution_allowed", "authorizes_trade"}) {
        if (!annex.contains(k) || !annex[k].is_boolean() || annex[k].get<bool>() != false)
            e.push_back(std::string("ANNEX_") + k + "_NOT_FALSE");
    }
    if (!annex.contains("analytical_score") || !annex["analytical_score"].is_null()) e.push_back("ANNEX_SCORE_NOT_NULL");
    if (annex.value("calibration_status", "") != "NOT_CALIBRATED") e.push_back("ANNEX_CALIBRATION_NOT_NOT_CALIBRATED");
    if (expected_ids.size() != kProductionUniverseSize) e.push_back("EXPECTED_UNIVERSE_NOT_NINE");
    if (!annex.contains("per_asset") || !annex["per_asset"].is_array()) { e.push_back("ANNEX_PER_ASSET_MISSING"); return e; }
    const std::set<std::string> expected(expected_ids.begin(), expected_ids.end());
    std::set<std::string> seen;
    for (const auto& row : annex["per_asset"]) {
        const std::string id = row.is_object() ? row.value("canonical_id", "") : "";
        if (!expected.count(id)) e.push_back("ANNEX_FOREIGN_CANONICAL_ID:" + id);
        else if (!seen.insert(id).second) e.push_back("ANNEX_DUPLICATE_CANONICAL_ID:" + id);
        if (!row.is_object() || !row.contains("analysis")) { e.push_back("ANNEX_ROW_ANALYSIS_MISSING:" + id); continue; }
        for (const auto& err : validate_analysis(row["analysis"])) e.push_back(err + ":" + id);
        if (row.value("data_status", "") != row["analysis"].value("data_status", "?")) e.push_back("ANNEX_ROW_STATUS_MISMATCH:" + id);
    }
    if (seen.size() != expected.size()) e.push_back("ANNEX_ASSET_COUNT_MISMATCH");
    return e;
}

// Consumer entry point: returns the annex only if fully valid; otherwise nullopt.
// The caller (daily report) must continue unchanged on nullopt.
inline std::optional<json> accept_annex(const json& annex,
                                        const std::vector<std::string>& expected_ids,
                                        const std::string& report_run_id) {
    if (!validate_annex(annex, expected_ids, report_run_id).empty()) return std::nullopt;
    return annex;
}

}  // namespace cfss::c10_annex
