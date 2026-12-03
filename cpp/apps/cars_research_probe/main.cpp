#include "cfss/cars_residual.hpp"
#include "cfss/hash.hpp"
#include "cfss/atomic_file.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

using json = nlohmann::json;

namespace {
json read_json(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("cars_input_open_failed");
    auto value = json::parse(input);
    if (!value.is_object()) throw std::runtime_error("cars_input_root_invalid");
    return value;
}

std::string read_raw(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("cars_hash_input_open_failed");
    return {std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
}

void write_output(const std::filesystem::path& path, const json& value) {
    cfss::write_file_atomic(path.string(), value.dump(2) + "\n", true);
}
}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: cars_research_probe <l1-market-data.json> <cars-research.json>\n";
        return 2;
    }

    try {
        const std::filesystem::path l1_path{argv[1]};
        const auto l1 = read_json(l1_path);
        if (!l1.contains("window") || !l1.at("window").is_object() ||
            !l1.at("window").contains("end_ms") ||
            !l1.at("window").at("end_ms").is_number_integer())
            throw std::runtime_error("cars_l1_decision_window_missing");

        const auto series = cfss::cars::load_series(l1);
        const auto l1_hash = cfss::sha256_hex(read_raw(l1_path));
        const std::vector<cfss::cars::Spec> specs{
            {1U, 1U, "CARS-1"}, {1U, 2U, "CARS-2"}, {1U, 3U, "CARS-3"},
            {4U, 1U, "CARS-4"}, {4U, 2U, "CARS-5"}, {4U, 3U, "CARS-6"}
        };

        json results = json::array();
        for (const auto& spec : specs) {
            const auto result = cfss::cars::run(series, spec);
            results.push_back(cfss::cars::to_json(result));
            std::cout << spec.id
                      << " status=" << result.status
                      << " aligned_bars=" << result.aligned_bar_count
                      << " trades=" << result.metrics.trade_count
                      << " win_cost_b=";
            if (result.metrics.win_rate_cost_b) std::cout << *result.metrics.win_rate_cost_b;
            else std::cout << "UNAVAILABLE";
            std::cout << " pf_cost_b=";
            if (result.metrics.profit_factor_cost_b) std::cout << *result.metrics.profit_factor_cost_b;
            else std::cout << "UNAVAILABLE";
            std::cout << '\n';
        }

        const auto provider = l1.value("provider", json::object());
        const json output{
            {"schema_version", "1.0.0"},
            {"artifact_type", "cfss_cars_v1_research_screen"},
            {"strategy_id", "CARS_V1"},
            {"status", "PRELIMINARY_ONLY"},
            {"reason", "FUNDING_HISTORY_WALK_FORWARD_DSR_PBO_AND_FINAL_OOS_GATES_NOT_COMPLETE"},
            {"source_run_id", l1.value("run_id", std::string{"UNKNOWN"})},
            {"source_scan_id", l1.value("scan_id", std::string{"UNKNOWN"})},
            {"decision_time_ms", l1.at("window").at("end_ms")},
            {"l1_sha256", l1_hash},
            {"universe", {
                {"expected_assets", 9},
                {"btc_is_benchmark", true},
                {"non_btc_ranked_assets", 8},
                {"cohort_status", "CANDIDATE_COHORT_NOT_V21_FREEZE_ACCEPTED"}
            }},
            {"data_provenance", {
                {"primary_provider_id", provider.value("primary_provider_id", std::string{"UNKNOWN"})},
                {"raw_market_data_persisted", false},
                {"funding_cost_status", "UNAVAILABLE_FOR_FULL_TWO_YEAR_HISTORY"},
                {"order_book_used", false},
                {"open_interest_used", false},
                {"volume_signal_used", false}
            }},
            {"validation", {
                {"walk_forward", "NOT_IMPLEMENTED"},
                {"dsr", "NOT_IMPLEMENTED"},
                {"pbo", "NOT_IMPLEMENTED"},
                {"multiple_testing", "SIX_PREREGISTERED_SPECIFICATIONS_NOT_YET_ADJUSTED"},
                {"cost_a", "0.04%+0.02% interpreted as round-trip"},
                {"cost_b", "0.04%+0.02% interpreted per-side; conservative"},
                {"funding", "UNAVAILABLE_NOT_INCLUDED"}
            }},
            {"actionable", false},
            {"signals_enabled", false},
            {"order_execution_enabled", false},
            {"promotion_decision", "BLOCKED"},
            {"specifications", results}
        };

        write_output(argv[2], output);
        std::cout << "CARS_RESEARCH_SCREEN=COMPLETE_PRELIMINARY_ONLY\n";
        std::cout << "CARS_RAW_MARKET_DATA_PERSISTED=false\n";
        std::cout << "CARS_SIGNALS_ENABLED=false\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "CARS_RESEARCH_PROBE_ERROR=" << error.what() << '\n';
        return 1;
    }
}
