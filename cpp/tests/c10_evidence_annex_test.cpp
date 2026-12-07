#include "cfss/c10_evidence_annex.hpp"
#include "cfss/c10_report.hpp"
#include "cfss/analytical_core.hpp"

#include <cmath>
#include <fstream>
#include <iostream>

using json = nlohmann::json;
namespace an = cfss::c10_annex;

namespace {
int checks = 0, failures = 0;
void check(bool c, const std::string& n) { ++checks; if (!c) { ++failures; std::cerr << "FAIL: " << n << '\n'; } }
bool has(const std::vector<std::string>& v, const std::string& prefix) {
    for (const auto& s : v) if (s.rfind(prefix, 0) == 0) return true;
    return false;
}

const char* kBases[9] = {"BTC", "ETH", "SOL", "BNB", "XRP", "DOGE", "ADA", "LINK", "AVAX"};
constexpr std::int64_t kHour = 3600000;

std::vector<cfss::analytical::Bar> zigzag(double phase) {
    std::vector<cfss::analytical::Bar> bars;
    for (int i = 0; i < 80; ++i) {
        const double mid = 100.0 + 5.0 * std::sin(0.45 * i + phase) + 0.05 * i;
        cfss::analytical::Bar b;
        b.open_ms = static_cast<std::int64_t>(i) * kHour;
        b.available_at_ms = b.open_ms + kHour;
        b.o = mid - 0.3; b.c = mid + 0.3; b.h = mid + 1.0; b.l = mid - 1.0; b.v = 1000.0 + i;
        bars.push_back(b);
    }
    return bars;
}

std::vector<std::string> ids() {
    std::vector<std::string> v;
    for (const char* b : kBases) v.push_back(std::string("cfss:asset:") + b);
    return v;
}

std::map<std::string, json> real_analyses() {
    std::map<std::string, json> m;
    int k = 0;
    for (const auto& id : ids()) {
        const auto bars = zigzag(0.1 * k++);
        cfss::analytical::Params p; p.interval_ms = kHour;
        const auto a = cfss::analytical::analyze(bars, 80 * kHour, p);
        m[id] = cfss::analytical::to_json(a, id, "1h");
    }
    return m;
}
}  // namespace

int main(int argc, char** argv) {
    const std::string run = "RUN-1";
    const auto expected = ids();
    const auto analyses = real_analyses();
    const json annex = an::build_annex(run, expected, analyses, "1h");

    check(an::validate_annex(annex, expected, run).empty(), "valid annex over real core output passes");
    check(an::accept_annex(annex, expected, run).has_value(), "accept_annex returns valid annex");
    check(annex["actionable"] == false && annex["authorizes_trade"] == false &&
          annex["analytical_score"].is_null() && annex["calibration_status"] == "NOT_CALIBRATED" &&
          annex["trade_execution_allowed"] == false, "frozen literals present on annex");

    // Determinism
    check(an::build_annex(run, expected, analyses, "1h").dump() == annex.dump(), "build is deterministic");

    // Frozen-literal tampering on the annex
    auto mut = [&](auto fn) { json a = annex; fn(a); return an::validate_annex(a, expected, run); };
    check(has(mut([](json& a) { a["actionable"] = true; }), "ANNEX_actionable_NOT_FALSE"), "annex actionable=true rejected");
    check(has(mut([](json& a) { a["authorizes_trade"] = true; }), "ANNEX_authorizes_trade_NOT_FALSE"), "authorizes_trade=true rejected");
    check(has(mut([](json& a) { a["trade_execution_allowed"] = true; }), "ANNEX_trade_execution_allowed_NOT_FALSE"), "trade_execution_allowed=true rejected");
    check(has(mut([](json& a) { a["analytical_score"] = 0.7; }), "ANNEX_SCORE_NOT_NULL"), "annex score != null rejected");
    check(has(mut([](json& a) { a["calibration_status"] = "CALIBRATED"; }), "ANNEX_CALIBRATION"), "annex CALIBRATED rejected");
    check(has(mut([](json& a) { a["schema"] = "x"; }), "ANNEX_SCHEMA_MISMATCH"), "wrong schema rejected");
    check(has(mut([](json& a) { a["report_run_id"] = "OTHER"; }), "ANNEX_RUN_ID_MISMATCH"), "run id mismatch rejected");

    // Per-asset analysis tampering
    check(has(mut([](json& a) { a["per_asset"][0]["analysis"]["actionable"] = true; }), "ANALYSIS_ACTIONABLE_NOT_FALSE"), "analysis actionable=true rejected");
    check(has(mut([](json& a) { a["per_asset"][1]["analysis"]["analytical_score"] = 1; }), "ANALYSIS_SCORE_NOT_NULL"), "analysis score rejected");
    check(has(mut([](json& a) { a["per_asset"][2]["analysis"]["calibration_status"] = "OK"; }), "ANALYSIS_calibration_status"), "analysis calibration rejected");
    check(has(mut([](json& a) { a["per_asset"][3]["analysis"]["confidence_status"] = "HIGH"; }), "ANALYSIS_confidence_status"), "analysis confidence rejected");
    check(has(mut([](json& a) { a["per_asset"][4]["analysis"]["trade_execution_allowed"] = true; }), "ANALYSIS_TRADE_EXECUTION_NOT_FALSE"), "analysis trade exec rejected");
    check(has(mut([](json& a) { a["per_asset"][5]["analysis"].erase("actionable"); }), "ANALYSIS_ACTIONABLE_NOT_FALSE"), "missing actionable key rejected (fail-closed)");
    check(has(mut([](json& a) { a["per_asset"][6]["analysis"]["actionable"] = "false"; }), "ANALYSIS_ACTIONABLE_NOT_FALSE"), "string 'false' rejected (type strict)");
    check(has(mut([](json& a) { a["per_asset"][7]["analysis"]["schema"] = "cfss.analytical_core.v0"; }), "ANALYSIS_SCHEMA_MISMATCH"), "analysis schema mismatch rejected");
    check(has(mut([](json& a) { a["per_asset"][0]["data_status"] = "INVALID"; }), "ANNEX_ROW_STATUS_MISMATCH"), "row status mismatch rejected");

    // Universe structure
    check(has(mut([](json& a) { a["per_asset"].erase(a["per_asset"].begin()); }), "ANNEX_ASSET_COUNT_MISMATCH"), "8 assets rejected");
    check(has(mut([](json& a) { a["per_asset"].push_back(a["per_asset"][0]); }), "ANNEX_DUPLICATE_CANONICAL_ID"), "duplicate id rejected");
    check(has(mut([](json& a) { a["per_asset"][0]["canonical_id"] = "cfss:asset:ZZZ"; }), "ANNEX_FOREIGN_CANONICAL_ID"), "foreign id rejected");
    {
        json a = annex; a["per_asset"].push_back(a["per_asset"][0]); a["per_asset"].back()["canonical_id"] = "cfss:asset:EXTRA";
        check(!an::validate_annex(a, expected, run).empty(), "10 assets rejected");
    }
    check(!an::validate_annex(json::array(), expected, run).empty(), "non-object annex rejected");
    check(!an::validate_annex(json::object(), expected, run).empty(), "empty annex rejected");
    {
        auto short_ids = expected; short_ids.pop_back();
        check(has(an::validate_annex(annex, short_ids, run), "EXPECTED_UNIVERSE_NOT_NINE"), "expected universe must be nine");
    }
    check(!an::accept_annex(json(nullptr), expected, run).has_value(), "null annex -> nullopt");
    check(!an::accept_annex(annex, expected, "").has_value(), "empty run id -> nullopt");

    // Valid-but-degraded analyses stay valid (INVALID data_status is carried, never promoted)
    {
        auto m = analyses;
        cfss::analytical::Params p; p.interval_ms = kHour;
        auto bad = zigzag(0.0); bad[10].available_at_ms = bad[10].open_ms;  // availability violation
        m[expected[0]] = cfss::analytical::to_json(cfss::analytical::analyze(bad, 80 * kHour, p), expected[0], "1h");
        const json a = an::build_annex(run, expected, m, "1h");
        check(a["per_asset"][0]["data_status"] == "INVALID" && an::validate_annex(a, expected, run).empty(),
              "INVALID core output is carried verbatim and stays non-actionable");
    }

    // No coupling: C10 report is byte-identical regardless of the annex.
    {
        json universe{{"version", "V21.1-PRODUCTION-9-V1"}, {"selection_freeze", {{"status", "NOT_VERIFIED"}}}, {"assets", json::array()}};
        for (const char* b : kBases)
            universe["assets"].push_back({{"canonical_id", std::string("cfss:asset:") + b}, {"base_symbol", b},
                                          {"quote_symbol", "USDT"}, {"symbol", std::string(b) + "USDT"}});
        json l2{{"instruments", json::array()}};
        for (const char* b : kBases)
            l2["instruments"].push_back({{"symbol", std::string(b) + "/USDT:USDT"}, {"state", "NO_QUALIFIED_SETUP"},
                                         {"reason_code", "NO_CANDIDATE"}, {"provider_id", "NONE"},
                                         {"data_quality", "REAL"}, {"confidence_status", "NOT_CALIBRATED"}, {"actionable", false}});
        const json gate{{"status", "BLOCKED"}, {"signals_enabled", false}};
        const std::string before = cfss::c10::to_json(cfss::c10::build_report_from_l2(universe, json::object(), l2, gate, run, 1)).dump();
        (void)an::validate_annex(annex, expected, run);
        json tampered = annex; tampered["per_asset"][0]["analysis"]["evidence_verdict"] = "BULLISH_EVIDENCE";
        (void)an::accept_annex(tampered, expected, run);
        const std::string after = cfss::c10::to_json(cfss::c10::build_report_from_l2(universe, json::object(), l2, gate, run, 1)).dump();
        check(before == after, "C10 report byte-identical with/without annex processing");
        const auto rep = cfss::c10::build_report_from_l2(universe, json::object(), l2, gate, run, 1);
        check(rep.actionable_signal_count == 0 && !rep.signals_enabled && rep.manual_execution_only && !rep.order_execution_enabled,
              "fail-closed release state unchanged by annex");
    }

    if (argc > 1) { std::ofstream(argv[1]) << annex.dump(2); }
    std::cout << "c10_evidence_annex_tests checks=" << checks << " failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
