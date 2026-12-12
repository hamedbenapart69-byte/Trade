#include "cfss/c10_report.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace cfss::c10;
using json = nlohmann::json;

namespace {
int checks = 0;
int failures = 0;

void check(bool condition, const std::string& name) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << name << '\n';
    }
}

const std::vector<std::pair<std::string, std::string>> assets{
    {"BTC", "Bitcoin"}, {"ETH", "Ethereum"}, {"SOL", "Solana"},
    {"BNB", "BNB"}, {"XRP", "XRP"}, {"DOGE", "Dogecoin"},
    {"ADA", "Cardano"}, {"LINK", "Chainlink"}, {"AVAX", "Avalanche"}
};

json make_universe(bool frozen = false) {
    json universe{{"version", "V21.1-PRODUCTION-9-V1"},
                  {"selection_freeze", {{"status", frozen ? "VERIFIED" : "NOT_VERIFIED"}}},
                  {"assets", json::array()}};
    for (const auto& [base, name] : assets) {
        universe["assets"].push_back({
            {"canonical_id", "cfss:asset:" + base},
            {"canonical_name", name},
            {"base_symbol", base},
            {"quote_symbol", "USDT"},
            {"symbol", base + "USDT"}
        });
    }
    return universe;
}

json make_l1() {
    json l1{{"instruments", json::array()}};
    for (const auto& [base, name] : assets) {
        (void)name;
        l1["instruments"].push_back({
            {"base", base}, {"quote", "USDT"}, {"settle", "USDT"},
            {"unified_symbol", base + "/USDT:USDT"},
            {"contract_type", "linear_perpetual"}, {"timeframe", "1h"},
            {"provider_id", "okx"},
            {"availability", {{"ohlcv", "AVAILABLE"}, {"funding", "AVAILABLE"},
                              {"open_interest", "AVAILABLE"}}},
            {"coverage", {{"ohlcv_coverage_pct", 100.0},
                          {"funding_coverage_days", 29.6666666667},
                          {"open_interest_coverage_days", 29.9583333333},
                          {"funding_freshness_status", "FRESH"},
                          {"open_interest_freshness_status", "FRESH"}}},
            {"field_routing", json::array({
                {{"field", "perpetual_ohlcv"}, {"status", "ROUTED"}, {"selected_provider_id", "okx"}},
                {{"field", "funding_rate"}, {"status", "ROUTED"}, {"selected_provider_id", "okx"}},
                {{"field", "open_interest"}, {"status", "ROUTED"}, {"selected_provider_id", "okx"}}
            })}
        });
    }
    return l1;
}

json make_l2(const std::string& state = "NO_QUALIFIED_SETUP",
             const std::string& data_quality = "REAL",
             bool actionable = false) {
    json l2{{"artifact_type", "cfss_l2_status_v1"},
            {"run_id", "sample-run"},
            {"instruments", json::array()}};
    for (const auto& [base, name] : assets) {
        (void)name;
        l2["instruments"].push_back({
            {"instrument_id", base + "-USDT-SWAP"},
            {"symbol", base + "/USDT:USDT"},
            {"state", state},
            {"reason_code", state == "NO_QUALIFIED_SETUP" ? "NO_VALIDATED_STRATEGY" : "DATA_OR_GATE_STATUS"},
            {"provider_id", "okx"},
            {"data_quality", data_quality},
            {"confidence_status", "NOT_CALIBRATED"},
            {"actionable", actionable},
            {"latest_candle_timestamp_ms", 1796554800000LL}
        });
    }
    return l2;
}

json blocked_gate() {
    return {{"signals_enabled", false}, {"status", "BLOCKED_RESEARCH_NOT_VALIDATED"}};
}

json open_gate() {
    return {{"signals_enabled", true}, {"status", "OPEN"}};
}
} // namespace

int main() {
    const auto universe = make_universe(false);
    const auto l1 = make_l1();
    const auto gate = blocked_gate();

    // 1. C10 is a read-only wrapper over the authoritative L2 state machine.
    auto l2 = make_l2();
    auto report = build_report_from_l2(universe, l1, l2, gate, "run-1", 1796561281459LL);
    check(report.complete && report.rows.size() == 9, "complete nine-row report");
    check(report.data_status == "OK", "healthy L1/L2 produces OK data status");
    check(report.universe_freeze_status == "NOT_VERIFIED", "candidate universe remains explicitly unfrozen");
    check(!report.signals_enabled && report.actionable_signal_count == 0, "blocked release cannot enable signals");
    check(report.release_decision == "BLOCKED_RESEARCH_NOT_VALIDATED", "preserve exact release decision");
    check(validate_report(report).empty(), "valid read-only C10 wrapper");
    for (const auto& row : report.rows) {
        check(row.state == State::NO_QUALIFIED_SETUP, "L2 state preserved without reclassification");
        check(row.data_class == "REAL" && row.data_quality == "REAL", "real data class and quality preserved");
        check(row.provider == "okx", "provider identity preserved");
    }

    // 2. A degraded L2 row remains degraded; the wrapper does not upgrade it.
    l2 = make_l2("MARKET_DATA_DEGRADED", "PARTIAL");
    report = build_report_from_l2(universe, l1, l2, gate, "run-2", 1796561281459LL);
    check(report.complete && report.data_status == "DEGRADED", "degraded L2 status preserved");
    check(report.rows[0].state == State::MARKET_DATA_DEGRADED, "degraded state preserved");
    check(validate_report(report).empty(), "valid degraded report");

    // 3. Coverage is the minimum of OHLCV, funding, and OI coverage.
    auto low_coverage_l1 = l1;
    low_coverage_l1["instruments"][0]["coverage"]["funding_coverage_days"] = 29.0;
    l2 = make_l2("MARKET_DATA_DEGRADED", "PARTIAL");
    report = build_report_from_l2(universe, low_coverage_l1, l2, gate, "run-3", 1796561281459LL);
    check(std::fabs(report.rows[0].coverage_ratio - (29.0 / 30.0)) < 1e-9,
          "coverage ratio uses minimum required field coverage");
    check(report.data_status == "DEGRADED" && validate_report(report).empty(),
          "low coverage remains a degraded but complete report");

    // 4. Missing L2 rows are explicit errors, not silently dropped.
    auto missing_l2 = make_l2();
    missing_l2["instruments"].erase(1);
    report = build_report_from_l2(universe, l1, missing_l2, gate, "run-4", 1796561281459LL);
    check(!report.complete && report.rows.size() == 9, "missing L2 row retains nine-row envelope");
    check(!validate_report(report).empty(), "missing L2 row rejected");

    // 5. Duplicate L2 rows are explicit errors.
    auto duplicate_l2 = make_l2();
    duplicate_l2["instruments"].push_back(duplicate_l2["instruments"][0]);
    report = build_report_from_l2(universe, l1, duplicate_l2, gate, "run-5", 1796561281459LL);
    check(!report.complete && !validate_report(report).empty(), "duplicate L2 row rejected");

    // 6. Unknown states are rejected; no fallback to a directional state.
    auto invalid_state_l2 = make_l2();
    invalid_state_l2["instruments"][0]["state"] = "WAIT";
    report = build_report_from_l2(universe, l1, invalid_state_l2, gate, "run-6", 1796561281459LL);
    check(!report.complete && report.rows[0].state == State::MARKET_DATA_DEGRADED,
          "unknown L2 state fails closed");
    check(!validate_report(report).empty(), "unknown L2 state is contract-invalid");

    // 7. Wrong L1 identity or missing route cannot be reported as REAL.
    auto wrong_identity_l1 = l1;
    wrong_identity_l1["instruments"][0]["unified_symbol"] = "BTC/USDC:USDC";
    l2 = make_l2("MARKET_DATA_DEGRADED", "PARTIAL");
    report = build_report_from_l2(universe, wrong_identity_l1, l2, gate, "run-7", 1796561281459LL);
    check(report.rows[0].data_class == "UNAVAILABLE" && report.rows[0].coverage_ratio == 0.0,
          "wrong L1 identity rejected");

    auto missing_route_l1 = l1;
    missing_route_l1["instruments"][0]["field_routing"][1]["status"] = "UNAVAILABLE";
    report = build_report_from_l2(universe, missing_route_l1, l2, gate, "run-8", 1796561281459LL);
    check(report.rows[0].data_class == "UNAVAILABLE", "missing field route rejected");

    // 8. Ambiguous duplicate L1 mappings are not selected.
    auto duplicate_l1 = l1;
    duplicate_l1["instruments"].push_back(duplicate_l1["instruments"][0]);
    report = build_report_from_l2(universe, duplicate_l1, l2, gate, "run-9", 1796561281459LL);
    check(report.rows[0].data_class == "UNAVAILABLE", "duplicate L1 mapping rejected");

    // 9. A directional L2 state cannot pass while the universe is unfrozen.
    auto directional_l2 = make_l2();
    directional_l2["instruments"][0]["state"] = "BUY_NOW";
    directional_l2["instruments"][0]["actionable"] = true;
    report = build_report_from_l2(universe, l1, directional_l2, open_gate(), "run-10", 1796561281459LL);
    check(!report.signals_enabled &&
          report.release_decision == "BLOCKED_UNIVERSE_NOT_FROZEN",
          "unfrozen universe blocks an otherwise open release gate");
    check(!validate_report(report).empty(), "directional state blocked while universe unfrozen");

    // 10. Directional state is representable only when release and universe are both open.
    auto frozen_universe = make_universe(true);
    report = build_report_from_l2(frozen_universe, l1, directional_l2, open_gate(),
                                  "run-11", 1796561281459LL);
    check(report.signals_enabled && report.actionable_signal_count == 1,
          "frozen universe and open gate preserve qualified directional state");
    check(validate_report(report).empty(), "valid directional report contract");

    // 11. Deterministic serialization and immutable manual-execution boundary.
    const auto serialized = to_json(report);
    check(serialized["manual_execution_only"] == true &&
          serialized["order_execution_enabled"] == false,
          "manual-only boundary in JSON");
    check(to_json(report) == serialized, "deterministic JSON serialization");

    // 12. Wrong universe size is rejected.
    auto ten_asset_universe = make_universe();
    ten_asset_universe["assets"].push_back({
        {"canonical_id", "cfss:asset:EXTRA"}, {"base_symbol", "EXTRA"},
        {"quote_symbol", "USDT"}, {"symbol", "EXTRAUSDT"}
    });
    report = build_report_from_l2(ten_asset_universe, l1, make_l2(), gate,
                                  "run-12", 1796561281459LL);
    check(!report.complete && !validate_report(report).empty(), "ten-asset universe rejected");

    std::cout << "c10_report_tests checks=" << checks << " failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
