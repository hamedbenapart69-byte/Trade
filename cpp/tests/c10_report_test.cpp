#include "cfss/c10_l1.hpp"
#include <iostream>
using namespace cfss::c10;
namespace {
int checks = 0, failures = 0;
void check(bool ok, const std::string& n) { ++checks; if (!ok) { ++failures; std::cerr << "FAIL: " << n << '\n'; } }
const std::vector<std::string> ids = {"cfss:asset:BTC","cfss:asset:ETH","cfss:asset:SOL","cfss:asset:BNB","cfss:asset:XRP",
                                       "cfss:asset:DOGE","cfss:asset:ADA","cfss:asset:LINK","cfss:asset:AVAX"};
AssetInput good(const std::string& id) {
    AssetInput a; a.canonical_id = id; a.symbol = id.substr(11) + "USDT"; a.data_healthy = true;
    a.data_class = "REAL"; a.coverage_ratio = 1.0; a.provider = "FIXTURE";
    return a;
}
std::vector<AssetInput> all_good() { std::vector<AssetInput> v; for (auto& i : ids) v.push_back(good(i)); return v; }
ReleaseGate open_gate() { return {true, "OPEN"}; }
}
int main() {
    // 1: no-signal day, blocked gate -> 9 rows, all NO_QUALIFIED_SETUP, valid
    auto r = build_report(ids, all_good(), ReleaseGate{}, "run1", "V21.1-PRODUCTION-9-V1");
    check(r.complete && r.rows.size() == 9, "complete nine rows");
    check(validate_report(r).empty(), "invariants hold");
    check(r.actionable_signal_count == 0, "zero actionable");
    for (auto& row : r.rows) check(row.state == State::NO_QUALIFIED_SETUP, "no setup " + row.canonical_id);
    // 2: candidates with release BLOCKED never become directional
    auto in = all_good();
    for (auto& a : in) { a.candidate_present = true; a.direction = Direction::LONG; a.entry_ready = true; a.risk_passed = true; }
    r = build_report(ids, in, ReleaseGate{}, "run2", "v");
    for (auto& row : r.rows) check(row.state == State::WATCHLIST && row.reason == "RELEASE_GATE_BLOCKED", "blocked->watchlist");
    check(r.actionable_signal_count == 0 && validate_report(r).empty(), "blocked actionable zero");
    // 3: gate open + all passed -> directional states
    in = all_good();
    in[0].candidate_present = true; in[0].direction = Direction::LONG;  in[0].entry_ready = true;  in[0].risk_passed = true;
    in[1].candidate_present = true; in[1].direction = Direction::SHORT; in[1].entry_ready = true;  in[1].risk_passed = true;
    in[2].candidate_present = true; in[2].direction = Direction::LONG;  in[2].entry_ready = false; in[2].risk_passed = true;
    in[3].candidate_present = true; in[3].direction = Direction::SHORT; in[3].entry_ready = false; in[3].risk_passed = true;
    in[4].candidate_present = true; in[4].direction = Direction::LONG;  in[4].entry_ready = true;  in[4].risk_passed = false; in[4].risk_reason = "G5_CORRELATED_EXPOSURE_CAP";
    r = build_report(ids, in, open_gate(), "run3", "v");
    check(r.rows[0].state == State::BUY_NOW, "BUY_NOW");
    check(r.rows[1].state == State::SELL_NOW, "SELL_NOW");
    check(r.rows[2].state == State::CONDITIONAL_BUY, "CONDITIONAL_BUY");
    check(r.rows[3].state == State::CONDITIONAL_SELL, "CONDITIONAL_SELL");
    check(r.rows[4].state == State::NO_QUALIFIED_SETUP && r.rows[4].reason == "G5_CORRELATED_EXPOSURE_CAP", "risk veto");
    check(r.actionable_signal_count == 2 && validate_report(r).empty(), "count 2 valid");
    // 4: degraded data variants
    in = all_good(); in[0].data_healthy = false; in[1].data_class = "PROXY"; in[2].coverage_ratio = 0.5; in[3].coverage_ratio = std::nan("");
    for (int i = 0; i < 4; ++i) { in[static_cast<std::size_t>(i)].candidate_present = true; in[static_cast<std::size_t>(i)].direction = Direction::LONG; in[static_cast<std::size_t>(i)].risk_passed = true; in[static_cast<std::size_t>(i)].entry_ready = true; }
    r = build_report(ids, in, open_gate(), "run4", "v");
    for (int i = 0; i < 4; ++i) check(r.rows[static_cast<std::size_t>(i)].state == State::MARKET_DATA_DEGRADED, "degraded " + std::to_string(i));
    // 5: missing asset keeps nine rows, incomplete, nothing actionable
    in = all_good(); in.pop_back();
    for (auto& a : in) { a.candidate_present = true; a.direction = Direction::LONG; a.risk_passed = true; a.entry_ready = true; }
    r = build_report(ids, in, open_gate(), "run5", "v");
    check(r.rows.size() == 9 && !r.complete && r.actionable_signal_count == 0, "missing asset fail-closed");
    check(r.rows[8].reason == "ASSET_INPUT_MISSING", "missing reason");
    check(validate_report(r).empty(), "missing report still contract-valid");
    // 6: duplicate and extra inputs
    in = all_good(); in.push_back(good("cfss:asset:BTC")); in.push_back(good("cfss:asset:XYZ"));
    r = build_report(ids, in, open_gate(), "run6", "v");
    check(r.rows.size() == 9 && !r.complete, "dup/extra incomplete");
    check(r.rows[0].reason == "DUPLICATE_ASSET_INPUT", "dup reason");
    // 7: universe of wrong size
    auto ten = ids; ten.push_back("cfss:asset:XYZ");
    r = build_report(ten, all_good(), open_gate(), "run7", "v");
    check(!r.complete, "ten-asset universe rejected");
    // 8: validator catches a tampered report
    r = build_report(ids, all_good(), ReleaseGate{}, "run8", "v");
    r.rows[0].state = State::BUY_NOW; r.actionable_signal_count = 1;
    check(!validate_report(r).empty(), "tampered report detected");
    // 9: JSON invariants
    r = build_report(ids, all_good(), ReleaseGate{}, "run9", "v");
    auto j = to_json(r);
    check(j["signals_enabled"] == false && j["release_decision"] == "BLOCKED" && j["order_execution_enabled"] == false &&
          j["manual_execution_only"] == true && j["actionable_signal_count"] == 0 && j["rows"].size() == 9, "json fail-closed fields");
    // 10: determinism
    check(to_json(build_report(ids, all_good(), ReleaseGate{}, "run9", "v")) == j, "deterministic");
    // 11: L1 mapping uses the actual V21.1 freshness and field-routing contract.
    nlohmann::json uni = {{"version", "V21.1-PRODUCTION-9-V1"},
                          {"selection_freeze", {{"status", "NOT_VERIFIED"}}},
                          {"assets", nlohmann::json::array()}};
    for (auto& id : ids) {
        const auto base = id.substr(11);
        uni["assets"].push_back({{"canonical_id", id}, {"base_symbol", base},
                                 {"symbol", base + "USDT"}, {"quote_symbol", "USDT"}});
    }
    const auto make_instrument = [](const std::string& base) {
        return nlohmann::json{
            {"base", base}, {"quote", "USDT"}, {"settle", "USDT"},
            {"unified_symbol", base + "/USDT:USDT"}, {"contract_type", "linear_perpetual"},
            {"timeframe", "1h"}, {"provider_id", "okx"},
            {"availability", {{"ohlcv", "AVAILABLE"}, {"funding", "AVAILABLE"}, {"open_interest", "AVAILABLE"}}},
            {"coverage", {{"ohlcv_coverage_pct", 100.0}, {"funding_coverage_days", 30.0},
                          {"open_interest_coverage_days", 30.0}, {"funding_freshness_status", "FRESH"},
                          {"open_interest_freshness_status", "FRESH"}}},
            {"field_routing", nlohmann::json::array({
                {{"field", "perpetual_ohlcv"}, {"status", "ROUTED"}, {"selected_provider_id", "okx"}},
                {{"field", "funding_rate"}, {"status", "ROUTED"}, {"selected_provider_id", "okx"}},
                {{"field", "open_interest"}, {"status", "ROUTED"}, {"selected_provider_id", "okx"}}
            })}
        };
    };
    nlohmann::json l1 = {{"instruments", nlohmann::json::array()}};
    for (auto& id : ids) l1["instruments"].push_back(make_instrument(id.substr(11)));
    auto mapped = inputs_from_l1(uni, l1);
    r = build_report(universe_ids(uni), mapped,
                     gate_from_json({{"signals_enabled", false}, {"status", "BLOCKED_RESEARCH_NOT_VALIDATED"}}),
                     "run11", "v");
    check(r.complete && r.actionable_signal_count == 0 && validate_report(r).empty(), "L1 healthy -> complete");
    for (auto& row : r.rows) check(row.state == State::NO_QUALIFIED_SETUP && row.provider == "okx", "L1 healthy row");

    // 12: funding/OI coverage contributes to the minimum coverage ratio.
    auto low_coverage = l1;
    low_coverage["instruments"][0]["coverage"]["funding_coverage_days"] = 29.0;
    mapped = inputs_from_l1(uni, low_coverage);
    check(mapped[0].coverage_ratio < 0.98, "funding coverage included in minimum ratio");
    r = build_report(universe_ids(uni), mapped, ReleaseGate{}, "run12", "v");
    check(r.rows[0].state == State::MARKET_DATA_DEGRADED, "sub-threshold funding coverage degraded");

    // 13: exact instrument identity and all required field routes are mandatory.
    auto wrong_identity = l1;
    wrong_identity["instruments"][0]["unified_symbol"] = "BTC/USDC:USDC";
    mapped = inputs_from_l1(uni, wrong_identity);
    check(!mapped[0].data_healthy && mapped[0].data_class == "UNAVAILABLE" && mapped[0].provider == "NONE", "wrong instrument identity rejected");

    auto missing_route = l1;
    missing_route["instruments"][0]["field_routing"][1]["status"] = "UNAVAILABLE";
    mapped = inputs_from_l1(uni, missing_route);
    check(!mapped[0].data_healthy && mapped[0].provider == "NONE", "unrouted required field degraded");

    // 14: ambiguous duplicate instrument mappings must not select the first row.
    auto duplicate = l1;
    duplicate["instruments"].push_back(duplicate["instruments"][0]);
    mapped = inputs_from_l1(uni, duplicate);
    check(!mapped[0].data_healthy && mapped[0].provider == "NONE", "duplicate instrument mapping rejected");

    // 15: missing and stale data remain fail-closed.
    auto stale = l1;
    stale["instruments"][0]["coverage"]["funding_freshness_status"] = "STALE";
    mapped = inputs_from_l1(uni, stale);
    check(!mapped[0].data_healthy, "stale funding degraded");
    stale["instruments"].erase(1);
    r = build_report(universe_ids(uni), inputs_from_l1(uni, stale), ReleaseGate{}, "run15", "v");
    check(r.rows[1].state == State::MARKET_DATA_DEGRADED, "absent instrument degraded");
    r = build_report(universe_ids(uni), inputs_from_l1(uni, nlohmann::json::object()), ReleaseGate{}, "run16", "v");
    check(r.rows.size() == 9 && r.actionable_signal_count == 0, "no L1 -> nine degraded rows");
    check(!gate_from_json({{"signals_enabled", true}, {"status", "BLOCKED"}}).signals_enabled, "gate needs OPEN");
    check(!gate_from_json(nlohmann::json(nullptr)).signals_enabled, "bad gate blocked");
    std::cout << "c10_report_tests checks=" << checks << " failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
