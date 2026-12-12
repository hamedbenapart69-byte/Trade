#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace cfss::c10 {

using json = nlohmann::json;

enum class State {
    BUY_NOW,
    SELL_NOW,
    CONDITIONAL_BUY,
    CONDITIONAL_SELL,
    WATCHLIST,
    NO_QUALIFIED_SETUP,
    MARKET_DATA_DEGRADED
};

inline std::string state_to_string(State state) {
    switch (state) {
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

inline bool is_valid_state(const std::string& value) {
    static const std::set<std::string> allowed{
        "BUY_NOW", "SELL_NOW", "CONDITIONAL_BUY", "CONDITIONAL_SELL",
        "WATCHLIST", "NO_QUALIFIED_SETUP", "MARKET_DATA_DEGRADED"
    };
    return allowed.contains(value);
}

struct Row {
    std::string canonical_id;
    std::string symbol;
    State state{State::MARKET_DATA_DEGRADED};
    std::string reason_code{"L2_ROW_MISSING"};
    std::string provider{"NONE"};
    std::string data_class{"UNAVAILABLE"};
    std::string data_quality{"UNAVAILABLE"};
    double coverage_ratio{0.0};
    std::string confidence_status{"NOT_CALIBRATED"};
    bool actionable{false};
    std::int64_t latest_candle_timestamp_ms{0};
};

struct Report {
    std::string schema{"cfss.c10_report.v1"};
    std::string run_id;
    std::int64_t generated_at_ms{0};
    std::string universe_version;
    std::string universe_freeze_status{"NOT_VERIFIED"};
    std::vector<std::string> expected_asset_ids;
    std::string data_status{"DEGRADED"};
    bool signals_enabled{false};
    std::string release_decision{"BLOCKED"};
    int actionable_signal_count{0};
    bool manual_execution_only{true};
    bool order_execution_enabled{false};
    bool complete{false};
    std::vector<std::string> errors;
    std::vector<Row> rows;
};

inline bool is_directional_state(State state) {
    return state == State::BUY_NOW || state == State::SELL_NOW;
}

inline std::optional<double> coverage_ratio_from_l1(const json& instrument) {
    const auto coverage = instrument.value("coverage", json::object());
    const auto ratio = [&coverage](const char* key, double denominator,
                                   bool percentage) -> std::optional<double> {
        const auto it = coverage.find(key);
        if (it == coverage.end() || !it->is_number()) return std::nullopt;
        const double raw = it->get<double>();
        if (!std::isfinite(raw) || raw < 0.0 || denominator <= 0.0) return std::nullopt;
        return std::clamp(percentage ? raw / 100.0 : raw / denominator, 0.0, 1.0);
    };
    const auto ohlcv = ratio("ohlcv_coverage_pct", 100.0, true);
    const auto funding = ratio("funding_coverage_days", 30.0, false);
    const auto oi = ratio("open_interest_coverage_days", 30.0, false);
    if (!ohlcv || !funding || !oi) return std::nullopt;
    return std::min({*ohlcv, *funding, *oi});
}

inline bool l1_fields_are_real_and_routed(const json& instrument) {
    const auto availability = instrument.value("availability", json::object());
    const auto coverage = instrument.value("coverage", json::object());
    const auto routes = instrument.value("field_routing", json::array());
    if (availability.value("ohlcv", "") != "AVAILABLE" ||
        availability.value("funding", "") != "AVAILABLE" ||
        availability.value("open_interest", "") != "AVAILABLE" ||
        coverage.value("funding_freshness_status", "") != "FRESH" ||
        coverage.value("open_interest_freshness_status", "") != "FRESH" ||
        !routes.is_array() || routes.size() != 3) {
        return false;
    }

    const std::set<std::string> required{
        "perpetual_ohlcv", "funding_rate", "open_interest"
    };
    std::set<std::string> observed;
    for (const auto& route : routes) {
        const std::string field = route.value("field", "");
        if (!required.contains(field) || !observed.insert(field).second ||
            route.value("status", "") != "ROUTED" ||
            route.value("selected_provider_id", "").empty()) {
            return false;
        }
    }
    return observed == required;
}

inline Report build_report_from_l2(const json& universe,
                                   const json& l1,
                                   const json& l2,
                                   const json& release_gate,
                                   const std::string& run_id,
                                   std::int64_t generated_at_ms) {
    Report report;
    report.run_id = run_id;
    report.generated_at_ms = generated_at_ms;
    report.universe_version = universe.value("version", "UNKNOWN");
    report.universe_freeze_status =
        universe.value("selection_freeze", json::object()).value("status", "NOT_VERIFIED");

    const auto assets = universe.value("assets", json::array());
    const auto l1_instruments = l1.value("instruments", json::array());
    const auto l2_instruments = l2.value("instruments", json::array());

    std::map<std::string, std::vector<const json*>> l2_by_symbol;
    for (const auto& item : l2_instruments) {
        const auto symbol = item.value("symbol", "");
        if (!symbol.empty()) l2_by_symbol[symbol].push_back(&item);
    }

    report.expected_asset_ids.reserve(assets.size());
    report.rows.reserve(assets.size());
    std::set<std::string> expected_seen;

    for (const auto& asset : assets) {
        const std::string canonical_id = asset.value("canonical_id", "");
        const std::string base = asset.value("base_symbol", "");
        const std::string quote = asset.value("quote_symbol", "");
        const std::string unified_symbol = base.empty() || quote.empty()
            ? "" : base + "/" + quote + ":" + quote;

        if (canonical_id.empty() || !expected_seen.insert(canonical_id).second) {
            report.errors.push_back("INVALID_OR_DUPLICATE_UNIVERSE_CANONICAL_ID");
            continue;
        }
        report.expected_asset_ids.push_back(canonical_id);

        Row row;
        row.canonical_id = canonical_id;
        row.symbol = unified_symbol.empty() ? asset.value("symbol", "") : unified_symbol;

        const auto l2_it = l2_by_symbol.find(unified_symbol);
        if (l2_it == l2_by_symbol.end() || l2_it->second.size() != 1) {
            row.reason_code = l2_it == l2_by_symbol.end()
                ? "L2_ROW_MISSING" : "L2_ROW_DUPLICATE";
            report.errors.push_back(row.reason_code + ":" + canonical_id);
            report.rows.push_back(std::move(row));
            continue;
        }

        const auto& l2_row = *l2_it->second.front();
        const std::string state_text = l2_row.value("state", "");
        if (!is_valid_state(state_text)) {
            report.errors.push_back("INVALID_C10_STATE:" + canonical_id);
            row.state = State::MARKET_DATA_DEGRADED;
        } else {
            if (state_text == "BUY_NOW") row.state = State::BUY_NOW;
            else if (state_text == "SELL_NOW") row.state = State::SELL_NOW;
            else if (state_text == "CONDITIONAL_BUY") row.state = State::CONDITIONAL_BUY;
            else if (state_text == "CONDITIONAL_SELL") row.state = State::CONDITIONAL_SELL;
            else if (state_text == "WATCHLIST") row.state = State::WATCHLIST;
            else if (state_text == "NO_QUALIFIED_SETUP") row.state = State::NO_QUALIFIED_SETUP;
            else row.state = State::MARKET_DATA_DEGRADED;
        }

        row.symbol = l2_row.value("symbol", row.symbol);
        row.reason_code = l2_row.value("reason_code", "L2_REASON_MISSING");
        row.provider = l2_row.value("provider_id", "NONE");
        row.data_quality = l2_row.value("data_quality", "UNAVAILABLE");
        row.confidence_status = l2_row.value("confidence_status", "NOT_CALIBRATED");
        row.actionable = l2_row.value("actionable", false);
        row.latest_candle_timestamp_ms = l2_row.value("latest_candle_timestamp_ms", std::int64_t{0});

        std::vector<const json*> l1_matches;
        for (const auto& instrument : l1_instruments) {
            if (instrument.value("base", "") == base &&
                instrument.value("quote", "") == quote &&
                instrument.value("settle", "") == quote &&
                instrument.value("contract_type", "") == "linear_perpetual" &&
                instrument.value("timeframe", "") == "1h" &&
                instrument.value("unified_symbol", "") == unified_symbol) {
                l1_matches.push_back(&instrument);
            }
        }
        if (l1_matches.size() == 1) {
            const auto& l1_row = *l1_matches.front();
            row.data_class = l1_fields_are_real_and_routed(l1_row) ? "REAL" : "UNAVAILABLE";
            const auto coverage = coverage_ratio_from_l1(l1_row);
            row.coverage_ratio = coverage.value_or(0.0);
        }

        report.rows.push_back(std::move(row));
    }

    const bool freeze_verified = report.universe_freeze_status == "VERIFIED";
    const std::string configured_release = release_gate.value("status", "BLOCKED");
    report.release_decision = configured_release;
    if (!freeze_verified && configured_release == "OPEN") {
        report.release_decision = "BLOCKED_UNIVERSE_NOT_FROZEN";
    }
    report.signals_enabled =
        release_gate.value("signals_enabled", false) &&
        report.release_decision == "OPEN" &&
        freeze_verified;

    for (const auto& row : report.rows) {
        if (row.actionable && is_directional_state(row.state)) {
            ++report.actionable_signal_count;
        }
    }

    const bool any_degraded = std::any_of(report.rows.begin(), report.rows.end(),
        [](const Row& row) {
            return row.state == State::MARKET_DATA_DEGRADED ||
                   row.data_class != "REAL" ||
                   row.data_quality != "REAL" ||
                   !std::isfinite(row.coverage_ratio) ||
                   row.coverage_ratio < 0.98;
        });
    report.data_status = any_degraded ? "DEGRADED" : "OK";
    report.complete = report.expected_asset_ids.size() == 9 &&
                      report.rows.size() == 9 &&
                      report.errors.empty();
    return report;
}

inline std::vector<std::string> validate_report(const Report& report) {
    std::vector<std::string> errors;
    if (report.schema != "cfss.c10_report.v1") errors.push_back("INVALID_SCHEMA");
    if (report.run_id.empty()) errors.push_back("MISSING_RUN_ID");
    if (report.generated_at_ms <= 0) errors.push_back("INVALID_GENERATED_AT");
    if (report.universe_freeze_status != "VERIFIED" &&
        report.universe_freeze_status != "NOT_VERIFIED") {
        errors.push_back("INVALID_UNIVERSE_FREEZE_STATUS");
    }
    if (report.expected_asset_ids.size() != 9 || report.rows.size() != 9) {
        errors.push_back("EXPECTED_EXACTLY_NINE_ASSETS");
    }

    std::set<std::string> expected(report.expected_asset_ids.begin(), report.expected_asset_ids.end());
    std::set<std::string> observed;
    int actionable = 0;
    bool any_degraded = false;

    for (const auto& row : report.rows) {
        if (row.canonical_id.empty() || !observed.insert(row.canonical_id).second) {
            errors.push_back("DUPLICATE_OR_EMPTY_CANONICAL_ID");
        }
        if (!expected.contains(row.canonical_id)) errors.push_back("UNEXPECTED_CANONICAL_ID");
        if (row.symbol.empty() || row.reason_code.empty() || row.provider.empty()) {
            errors.push_back("MISSING_ROW_METADATA");
        }
        if (row.data_class != "REAL" && row.data_class != "PROXY" &&
            row.data_class != "UNAVAILABLE") {
            errors.push_back("INVALID_DATA_CLASS");
        }
        if (row.data_quality != "REAL" && row.data_quality != "PARTIAL" &&
            row.data_quality != "UNAVAILABLE") {
            errors.push_back("INVALID_DATA_QUALITY");
        }
        if (!std::isfinite(row.coverage_ratio) ||
            row.coverage_ratio < 0.0 || row.coverage_ratio > 1.0) {
            errors.push_back("INVALID_COVERAGE_RATIO");
        }
        if (row.actionable && !is_directional_state(row.state)) {
            errors.push_back("ACTIONABLE_WITH_NON_DIRECTIONAL_STATE");
        }
        if (row.actionable && is_directional_state(row.state)) ++actionable;
        if (row.state == State::MARKET_DATA_DEGRADED ||
            row.data_class != "REAL" || row.data_quality != "REAL" ||
            row.coverage_ratio < 0.98) {
            any_degraded = true;
            if (row.state != State::MARKET_DATA_DEGRADED) {
                errors.push_back("NON_DEGRADED_STATE_WITH_DEGRADED_DATA");
            }
        }
        if (is_directional_state(row.state) &&
            (!report.signals_enabled ||
             report.release_decision != "OPEN" ||
             report.universe_freeze_status != "VERIFIED")) {
            errors.push_back("DIRECTIONAL_STATE_WHILE_RELEASE_BLOCKED");
        }
    }

    if (observed != expected) errors.push_back("UNIVERSE_ROW_SET_MISMATCH");
    if (actionable != report.actionable_signal_count) errors.push_back("ACTIONABLE_COUNT_MISMATCH");
    if (!report.signals_enabled && report.actionable_signal_count != 0) {
        errors.push_back("SIGNALS_DISABLED_WITH_ACTIONABLE_ROWS");
    }
    if (report.signals_enabled && report.universe_freeze_status != "VERIFIED") {
        errors.push_back("SIGNALS_ENABLED_WITH_UNFROZEN_UNIVERSE");
    }
    if (report.manual_execution_only != true || report.order_execution_enabled != false) {
        errors.push_back("EXECUTION_BOUNDARY_VIOLATION");
    }
    if (report.data_status != (any_degraded ? "DEGRADED" : "OK")) {
        errors.push_back("DATA_STATUS_MISMATCH");
    }
    if (report.complete != (report.errors.empty() && report.expected_asset_ids.size() == 9 &&
                            report.rows.size() == 9)) {
        errors.push_back("COMPLETENESS_FLAG_MISMATCH");
    }
    errors.insert(errors.end(), report.errors.begin(), report.errors.end());
    return errors;
}

inline json to_json(const Report& report) {
    json rows = json::array();
    for (const auto& row : report.rows) {
        rows.push_back({
            {"canonical_id", row.canonical_id},
            {"symbol", row.symbol},
            {"state", state_to_string(row.state)},
            {"reason_code", row.reason_code},
            {"provider", row.provider},
            {"data_class", row.data_class},
            {"data_quality", row.data_quality},
            {"coverage_ratio", row.coverage_ratio},
            {"confidence_status", row.confidence_status},
            {"actionable", row.actionable},
            {"latest_candle_timestamp_ms", row.latest_candle_timestamp_ms}
        });
    }
    return {
        {"schema", report.schema},
        {"run_id", report.run_id},
        {"generated_at_ms", report.generated_at_ms},
        {"universe_version", report.universe_version},
        {"universe_freeze_status", report.universe_freeze_status},
        {"expected_asset_ids", report.expected_asset_ids},
        {"data_status", report.data_status},
        {"signals_enabled", report.signals_enabled},
        {"release_decision", report.release_decision},
        {"actionable_signal_count", report.actionable_signal_count},
        {"manual_execution_only", report.manual_execution_only},
        {"order_execution_enabled", report.order_execution_enabled},
        {"complete", report.complete},
        {"errors", report.errors},
        {"rows", rows}
    };
}

} // namespace cfss::c10
