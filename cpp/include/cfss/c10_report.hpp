#pragma once
// C10 daily reporting contract (V21 / V21.1 section 8): exactly nine canonical
// assets, exactly one of seven states per asset, fail-closed by construction.
// Pure computation, no I/O. Status: IMPLEMENTED + UNIT_TESTED only.
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <nlohmann/json.hpp>
#include <set>
#include <string>
#include <vector>

namespace cfss::c10 {

enum class State {
    BUY_NOW, SELL_NOW, CONDITIONAL_BUY, CONDITIONAL_SELL,
    WATCHLIST, NO_QUALIFIED_SETUP, MARKET_DATA_DEGRADED
};

inline const char* to_string(State s) {
    switch (s) {
        case State::BUY_NOW: return "BUY_NOW";
        case State::SELL_NOW: return "SELL_NOW";
        case State::CONDITIONAL_BUY: return "CONDITIONAL_BUY";
        case State::CONDITIONAL_SELL: return "CONDITIONAL_SELL";
        case State::WATCHLIST: return "WATCHLIST";
        case State::NO_QUALIFIED_SETUP: return "NO_QUALIFIED_SETUP";
        case State::MARKET_DATA_DEGRADED: return "MARKET_DATA_DEGRADED";
    }
    return "MARKET_DATA_DEGRADED";
}

inline bool is_directional(State s) {
    return s == State::BUY_NOW || s == State::SELL_NOW ||
           s == State::CONDITIONAL_BUY || s == State::CONDITIONAL_SELL;
}
inline bool is_actionable_now(State s) {
    return s == State::BUY_NOW || s == State::SELL_NOW;
}

constexpr std::size_t kProductionUniverseSize = 9;
// Engineering data-quality parameter (not a statistical gate).
constexpr double kMinCoverageRatio = 0.98;

enum class Direction { NONE, LONG, SHORT };

struct AssetInput {
    std::string canonical_id;
    std::string symbol;
    bool data_healthy{false};            // run-level provider checks passed for this asset
    std::string data_class{"UNAVAILABLE"}; // REAL | PROXY | UNAVAILABLE
    double coverage_ratio{0.0};
    std::string provider{"NONE"};
    bool candidate_present{false};       // an independently validated engine produced a candidate
    Direction direction{Direction::NONE};
    bool entry_ready{false};             // true: immediate; false: conditional
    bool risk_passed{false};             // Stage 7 RISK_CHECKS_PASSED_MANUAL_REVIEW_ONLY
    std::string risk_reason{"RISK_INPUTS_UNAVAILABLE"};
};

struct ReleaseGate {
    bool signals_enabled{false};
    std::string status{"BLOCKED"};
};

struct Row {
    std::string canonical_id, symbol, reason, provider, data_class;
    State state{State::MARKET_DATA_DEGRADED};
    double coverage_ratio{0.0};
};

struct Report {
    std::string run_id, universe_version;
    ReleaseGate release;
    std::vector<Row> rows;
    std::vector<std::string> errors;     // structural defects (missing/duplicate/extra)
    int actionable_signal_count{0};
    bool complete{false};
    static constexpr bool manual_execution_only = true;
    static constexpr bool order_execution_enabled = false;
};

inline Row classify(const AssetInput& in, const ReleaseGate& gate) {
    Row r;
    r.canonical_id = in.canonical_id;
    r.symbol = in.symbol;
    r.provider = in.provider;
    r.data_class = in.data_class;
    r.coverage_ratio = in.coverage_ratio;
    const bool cov_ok = std::isfinite(in.coverage_ratio) && in.coverage_ratio >= kMinCoverageRatio &&
                        in.coverage_ratio <= 1.0;
    if (!in.data_healthy || in.data_class != "REAL" || !cov_ok) {
        r.state = State::MARKET_DATA_DEGRADED;
        r.reason = !in.data_healthy ? "DATA_NOT_HEALTHY"
                   : in.data_class != "REAL" ? "DATA_CLASS_NOT_REAL"
                                             : "COVERAGE_BELOW_MINIMUM";
        return r;
    }
    if (!in.candidate_present || in.direction == Direction::NONE) {
        r.state = State::NO_QUALIFIED_SETUP;
        r.reason = "NO_VALIDATED_CANDIDATE";
        return r;
    }
    if (!gate.signals_enabled || gate.status != "OPEN") {
        r.state = State::WATCHLIST;           // observed only, never actionable
        r.reason = "RELEASE_GATE_BLOCKED";
        return r;
    }
    if (!in.risk_passed) {
        r.state = State::NO_QUALIFIED_SETUP;
        r.reason = in.risk_reason.empty() ? "RISK_GATE_NOT_PASSED" : in.risk_reason;
        return r;
    }
    const bool buy = in.direction == Direction::LONG;
    r.state = in.entry_ready ? (buy ? State::BUY_NOW : State::SELL_NOW)
                             : (buy ? State::CONDITIONAL_BUY : State::CONDITIONAL_SELL);
    r.reason = "ALL_GATES_PASSED_MANUAL_REVIEW_ONLY";
    return r;
}

// expected_ids: frozen universe (canonical ids, in manifest order).
inline Report build_report(const std::vector<std::string>& expected_ids,
                           const std::vector<AssetInput>& inputs, const ReleaseGate& gate,
                           const std::string& run_id, const std::string& universe_version) {
    Report rep;
    rep.run_id = run_id;
    rep.universe_version = universe_version;
    rep.release = gate;
    std::set<std::string> expected(expected_ids.begin(), expected_ids.end());
    if (expected_ids.size() != kProductionUniverseSize || expected.size() != kProductionUniverseSize)
        rep.errors.push_back("UNIVERSE_NOT_EXACTLY_NINE_UNIQUE");
    std::map<std::string, AssetInput> by_id;
    for (const auto& in : inputs) {
        if (!expected.count(in.canonical_id)) { rep.errors.push_back("EXTRA_ASSET:" + in.canonical_id); continue; }
        if (!by_id.emplace(in.canonical_id, in).second) rep.errors.push_back("DUPLICATE_ASSET:" + in.canonical_id);
    }
    for (const auto& id : expected_ids) {
        auto it = by_id.find(id);
        if (it == by_id.end()) {
            Row r;
            r.canonical_id = id;
            r.state = State::MARKET_DATA_DEGRADED;
            r.reason = "ASSET_INPUT_MISSING";
            rep.errors.push_back("MISSING_ASSET:" + id);
            rep.rows.push_back(r);
        } else if (std::count(rep.errors.begin(), rep.errors.end(), "DUPLICATE_ASSET:" + id) > 0) {
            Row r = classify(it->second, gate);   // duplicates never yield an actionable row
            r.state = State::MARKET_DATA_DEGRADED;
            r.reason = "DUPLICATE_ASSET_INPUT";
            rep.rows.push_back(r);
        } else {
            rep.rows.push_back(classify(it->second, gate));
        }
    }
    for (const auto& r : rep.rows) if (is_actionable_now(r.state)) ++rep.actionable_signal_count;
    rep.complete = rep.errors.empty() && rep.rows.size() == kProductionUniverseSize;
    // Structural defect => no row may be actionable.
    if (!rep.complete)
        for (auto& r : rep.rows)
            if (is_directional(r.state)) { r.state = State::MARKET_DATA_DEGRADED; r.reason = "REPORT_INCOMPLETE"; }
    rep.actionable_signal_count = 0;
    for (const auto& r : rep.rows) if (is_actionable_now(r.state)) ++rep.actionable_signal_count;
    return rep;
}

// Independent invariant check; returns violations (empty = contract holds).
inline std::vector<std::string> validate_report(const Report& rep) {
    std::vector<std::string> v;
    if (rep.rows.size() != kProductionUniverseSize) v.push_back("ROW_COUNT_NOT_NINE");
    std::set<std::string> ids;
    for (const auto& r : rep.rows) {
        if (!ids.insert(r.canonical_id).second) v.push_back("DUPLICATE_ROW:" + r.canonical_id);
        if (r.reason.empty()) v.push_back("EMPTY_REASON:" + r.canonical_id);
        if (is_directional(r.state) && (!rep.release.signals_enabled || rep.release.status != "OPEN"))
            v.push_back("DIRECTIONAL_WHILE_RELEASE_BLOCKED:" + r.canonical_id);
        if (is_directional(r.state) && (r.data_class != "REAL" || r.coverage_ratio < kMinCoverageRatio))
            v.push_back("DIRECTIONAL_ON_NON_REAL_DATA:" + r.canonical_id);
    }
    int n = 0;
    for (const auto& r : rep.rows) if (is_actionable_now(r.state)) ++n;
    if (n != rep.actionable_signal_count) v.push_back("ACTIONABLE_COUNT_MISMATCH");
    if (!rep.release.signals_enabled && rep.actionable_signal_count != 0) v.push_back("ACTIONABLE_WHILE_DISABLED");
    return v;
}

inline nlohmann::json to_json(const Report& rep) {
    nlohmann::json j;
    j["schema"] = "cfss.c10_report.v1";
    j["run_id"] = rep.run_id;
    j["universe_version"] = rep.universe_version;
    j["signals_enabled"] = rep.release.signals_enabled;
    j["release_decision"] = rep.release.status;
    j["actionable_signal_count"] = rep.actionable_signal_count;
    j["manual_execution_only"] = Report::manual_execution_only;
    j["order_execution_enabled"] = Report::order_execution_enabled;
    j["complete"] = rep.complete;
    j["errors"] = rep.errors;
    j["rows"] = nlohmann::json::array();
    for (const auto& r : rep.rows)
        j["rows"].push_back({{"canonical_id", r.canonical_id}, {"symbol", r.symbol},
                             {"state", to_string(r.state)}, {"reason", r.reason},
                             {"provider", r.provider}, {"data_class", r.data_class},
                             {"coverage_ratio", r.coverage_ratio}});
    return j;
}

} // namespace cfss::c10
