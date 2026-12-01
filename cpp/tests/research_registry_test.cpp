#include "cfss/research_registry.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {
int failures = 0;
void check(bool condition, const std::string& name) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL " << name << "\n";
    }
}

cfss::research::json valid_experiment() {
    using cfss::research::json;
    return {
        {"artifact_type", "cfss_research_experiment_v1"},
        {"experiment_id", "CFSS-EXP-2026-0001"},
        {"research_family", "funding_basis_dislocation"},
        {"mechanism_id", "PERP_BASIS_MEAN_REVERSION_V1"},
        {"asset_universe_id", "research-universe-v1"},
        {"code_commit_sha", std::string(40, 'a')},
        {"owner_approval_ref", "CHAT_APPROVAL_STAGE0_RESEARCH_FOUNDATION_V1"},
        {"created_at_utc", "2026-12-01T12:00:00Z"},
        {"hypothesis", {
            {"research_question", "Does extreme perp basis predict subsequent basis compression?"},
            {"expected_direction", "POSITIVE"},
            {"horizon", "4h"},
            {"minimum_effect_bps", 2.0},
            {"market_mechanism", "Funding and basis dislocation under constrained arbitrage capital"},
            {"measurable_prediction", "Top decile absolute basis predicts positive 4h basis convergence after costs"},
            {"falsification_condition", "No positive net basis convergence in untouched OOS windows"},
            {"primary_metric", "OOS_NET_EXPECTANCY"},
            {"expected_success_regime", "High funding dispersion and stable liquidity"},
            {"expected_failure_regime", "Disorderly volatility and impaired venue connectivity"}
        }},
        {"data", {
            {"snapshot_id", "SNAPSHOT-TEST-FIXTURE-001"},
            {"snapshot_uri", "fixture://not-market-data"},
            {"snapshot_sha256", std::string(64, 'b')},
            {"snapshot_hash_status", "NOT_VERIFIED"},
            {"data_class", "PROXY"},
            {"provider_ids", json::array()},
            {"coverage_start_utc", "2024-01-01T00:00:00Z"},
            {"coverage_end_utc", "2025-01-01T00:00:00Z"},
            {"provenance_status", "NOT_VERIFIED"},
            {"limitations", "TEST_FIXTURE_ONLY; synthetic schema fixture, not market data."}
        }},
        {"execution", {
            {"signal_confirmation", "CLOSED_BAR_ONLY"},
            {"entry_rule", "NEXT_BAR_OPEN"},
            {"commission_pct", 0.04},
            {"slippage_pct", 0.02},
            {"cost_basis", "UNRESOLVED"},
            {"funding_cost_status", "REQUIRES_FIELD_LEVEL_FUNDING_CASHFLOW"}
        }},
        {"validation_plan", {
            {"walk_forward", true},
            {"out_of_sample", true},
            {"parameter_stability", true},
            {"cost_sensitivity", true},
            {"pbo", true},
            {"deflated_sharpe", true},
            {"regime_analysis", true},
            {"benchmark_comparison", true},
            {"final_holdout_policy", "PRESERVE_UNTOUCHED"}
        }},
        {"lifecycle_status", "REGISTERED_NOT_EXECUTED"},
        {"production_eligible", false},
        {"signals_enabled", false},
        {"order_execution_enabled", false}
    };
}
}

int main() {
    using namespace cfss::research;
    const auto base = std::filesystem::temp_directory_path() / "cfss-research-foundation-tests";
    std::error_code ec;
    std::filesystem::remove_all(base, ec);
    std::filesystem::create_directories(base);

    auto valid = valid_experiment();
    const auto v = validate_experiment(valid);
    check(v.valid, "valid_experiment");
    check(!v.execution_eligible, "proxy_fixture_blocks_execution");

    auto bad_hypothesis = valid;
    bad_hypothesis["hypothesis"].erase("falsification_condition");
    check(!validate_experiment(bad_hypothesis).valid, "falsification_required");

    auto bad_hash = valid;
    bad_hash["data"]["snapshot_sha256"] = "bad";
    check(!validate_experiment(bad_hash).valid, "snapshot_hash_format");

    auto missing_provider = valid;
    missing_provider["data"]["data_class"] = "REAL";
    missing_provider["data"]["provenance_status"] = "VERIFIED";
    missing_provider["data"]["snapshot_hash_status"] = "VERIFIED";
    missing_provider["data"]["provider_ids"] = json::array();
    check(!validate_experiment(missing_provider).valid, "real_requires_provider_identity");

    auto unverified_real = valid;
    unverified_real["data"]["data_class"] = "REAL";
    check(!validate_experiment(unverified_real).valid, "real_requires_verified_provenance");

    auto proxy = valid;
    proxy["data"]["data_class"] = "PROXY";
    proxy["data"]["provider_ids"] = json::array();
    proxy["data"].erase("limitations");
    check(!validate_experiment(proxy).valid, "proxy_requires_limitations");

    auto fake_real = valid;
    fake_real["data"]["data_class"] = "PROXY";
    fake_real["data"]["provenance_status"] = "VERIFIED";
    check(!validate_experiment(fake_real).valid, "proxy_cannot_claim_verified_real");

    auto relaxed_cost = valid;
    relaxed_cost["execution"]["commission_pct"] = 0.01;
    check(!validate_experiment(relaxed_cost).valid, "commission_gate_immutable");

    auto relaxed_slippage = valid;
    relaxed_slippage["execution"]["slippage_pct"] = 0.0;
    check(!validate_experiment(relaxed_slippage).valid, "slippage_gate_immutable");

    auto same_bar = valid;
    same_bar["execution"]["entry_rule"] = "SAME_BAR_CLOSE";
    check(!validate_experiment(same_bar).valid, "next_bar_open_required");

    auto missing_holdout = valid;
    missing_holdout["validation_plan"]["final_holdout_policy"] = "USE_FOR_TUNING";
    check(!validate_experiment(missing_holdout).valid, "holdout_must_remain_untouched");

    auto enabled = valid;
    enabled["signals_enabled"] = true;
    check(!validate_experiment(enabled).valid, "signals_fail_closed");

    const auto ledger = base / "trial-ledger.jsonl";
    std::string error;
    check(append_registered_experiment(ledger, valid, &error), "first_registration");
    check(verify_ledger(ledger, &error), "verify_first_event");
    check(!append_registered_experiment(ledger, valid, &error), "duplicate_experiment_rejected");
    check(append_registered_experiment(ledger, [&] {
        auto x = valid;
        x["experiment_id"] = "CFSS-EXP-2026-0002";
        x["created_at_utc"] = "2026-12-01T12:01:00Z";
        return x;
    }(), &error), "second_registration");
    check(verify_ledger(ledger, &error), "verify_two_event_chain");

    {
        std::ofstream out(ledger, std::ios::app);
        out << "{\"tampered\":true}\n";
    }
    check(!verify_ledger(ledger, &error), "tampered_chain_rejected");

    const auto broken = base / "broken.jsonl";
    {
        std::ofstream out(broken);
        out << "{\"sequence\":1}\n";
    }
    check(!verify_ledger(broken, &error), "malformed_chain_rejected");

    std::filesystem::remove_all(base, ec);
    if (failures != 0) {
        std::cerr << "RESEARCH_FOUNDATION_TESTS=FAIL count=" << failures << "\n";
        return 1;
    }
    std::cout << "RESEARCH_FOUNDATION_TESTS=PASS cases=20\n";
    return 0;
}
