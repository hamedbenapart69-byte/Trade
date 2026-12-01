#include "cfss/kucoin_provider.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using json = nlohmann::json;
constexpr std::int64_t kTwoYearsMs = 730LL * cfss::kucoin::kDayMs;

std::int64_t ceil_to_hour(std::int64_t timestamp_ms) {
    return ((timestamp_ms + cfss::kucoin::kHourMs - 1LL) /
            cfss::kucoin::kHourMs) * cfss::kucoin::kHourMs;
}

void write_report(const std::filesystem::path& path, const json& report) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) throw std::runtime_error("kucoin_2y_probe_output_open_failed");
    output << report.dump(2) << '\n';
    if (!output) throw std::runtime_error("kucoin_2y_probe_output_write_failed");
}
} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path universe_path =
        argc > 1 ? argv[1] : "config/universe.json";
    const std::filesystem::path output_path =
        argc > 2 ? argv[2] : "kucoin-2y-ohlcv-coverage.json";

    json report = {
        {"schema_version", "1.0.0"},
        {"artifact_type", "cfss_kucoin_2y_ohlcv_coverage_probe_v1"},
        {"provider_id", "kucoin"},
        {"generated_at_utc", cfss::kucoin::utc_iso(cfss::kucoin::now_ms())},
        {"history_target_days", 730},
        {"minimum_coverage_pct", 98.0},
        {"maximum_gap_hours", 2},
        {"target_assets", 0},
        {"passed_assets", 0},
        {"partial_assets", 0},
        {"failed_assets", 0},
        {"status", "NOT_RUN"},
        {"production_eligible", false},
        {"license_status", "OWNER_REVIEW_REQUIRED"},
        {"geography_status", "GITHUB_ACTIONS_LIVE_ONLY_NOT_PROVIDER_CONFIRMED"},
        {"raw_market_data_persisted", false},
        {"signals_enabled", false},
        {"order_execution_enabled", false},
        {"assets", json::array()},
        {"errors", json::array()}
    };

    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        report["status"] = "FAILED";
        report["errors"].push_back("curl_global_init_failed");
        write_report(output_path, report);
        return 2;
    }

    try {
        std::ifstream input(universe_path, std::ios::binary);
        if (!input) throw std::runtime_error("universe_manifest_open_failed");
        const json universe = json::parse(input);
        if (!universe.is_object() || !universe.contains("assets") ||
            !universe.at("assets").is_array() || universe.at("assets").size() != 9U) {
            throw std::runtime_error("production_universe_must_contain_exactly_nine_assets");
        }

        const auto& contracts = cfss::kucoin::active_contracts_cached();
        const auto now = cfss::kucoin::now_ms();
        const auto end_ms = (now / cfss::kucoin::kHourMs) * cfss::kucoin::kHourMs;
        const auto requested_start_ms = end_ms - kTwoYearsMs;
        report["target_assets"] = universe.at("assets").size();

        for (const auto& asset : universe.at("assets")) {
            const std::string base = asset.value("base_symbol", std::string{});
            json item = {
                {"canonical_symbol", base + "USDT"},
                {"provider_instrument_id", nullptr},
                {"status", "PARTIAL"},
                {"errors", json::array()}
            };
            try {
                const auto contract = cfss::kucoin::find_contract(contracts, base);
                if (!contract) {
                    item["errors"].push_back("kucoin_linear_usdt_perpetual_contract_not_found");
                } else {
                    const auto effective_start_ms =
                        std::max(requested_start_ms, ceil_to_hour(contract->listing_time_ms));
                    item["provider_instrument_id"] = contract->symbol;
                    item["listing_time_ms"] = contract->listing_time_ms;
                    item["requested_start_ms"] = requested_start_ms;
                    item["effective_start_ms"] = effective_start_ms;
                    item["end_ms"] = end_ms;
                    item["listing_limited"] = effective_start_ms > requested_start_ms;
                    if (effective_start_ms >= end_ms) {
                        item["errors"].push_back("contract_listing_time_outside_history_window");
                    } else {
                        const auto candles = cfss::kucoin::fetch_candles(
                            *contract, effective_start_ms, end_ms);
                        const auto coverage = cfss::kucoin::summarize_hourly_candle_coverage(
                            candles, effective_start_ms, end_ms, now, 98.0,
                            2LL * cfss::kucoin::kHourMs);
                        const auto expected_days = static_cast<double>(
                            end_ms - effective_start_ms) /
                            static_cast<double>(cfss::kucoin::kDayMs);
                        const bool full_history_window = expected_days >= 700.0;
                        const bool coverage_pass = coverage.value("status", std::string{}) == "PASS";
                        const bool pass = full_history_window && coverage_pass;
                        item["history_target_days"] = 730;
                        item["effective_history_days"] = expected_days;
                        item["full_2y_history_window"] = full_history_window;
                        item["coverage"] = coverage;
                        item["status"] = pass ? "PASS" : "PARTIAL";
                        if (!full_history_window)
                            item["errors"].push_back("listing_history_shorter_than_700_days");
                        if (!coverage_pass)
                            item["errors"].push_back("hourly_ohlcv_coverage_not_qualified");
                    }
                }
            } catch (const std::exception& error) {
                item["status"] = "FAILED";
                item["errors"].push_back(std::string{"live_probe_exception:"} + error.what());
            }

            const auto status = item.value("status", std::string{"FAILED"});
            if (status == "PASS") {
                report["passed_assets"] = report["passed_assets"].get<std::size_t>() + 1U;
            } else if (status == "PARTIAL") {
                report["partial_assets"] = report["partial_assets"].get<std::size_t>() + 1U;
            } else {
                report["failed_assets"] = report["failed_assets"].get<std::size_t>() + 1U;
            }
            report["assets"].push_back(std::move(item));
        }

        const auto passed = report["passed_assets"].get<std::size_t>();
        const auto partial = report["partial_assets"].get<std::size_t>();
        const auto failed = report["failed_assets"].get<std::size_t>();
        report["status"] = passed == 9U ? "PASS" : (failed > 0U ? "DEGRADED" : "PARTIAL");
        report["interpretation"] =
            "This live probe measures whether KuCoin supplies at least 700 days of closed 1h "
            "OHLCV per production asset with >=98% slot coverage, no gap above 2h, and a fresh "
            "latest candle. A successful workflow execution only means the probe completed; "
            "PARTIAL/DEGRADED coverage is not production equivalence. No raw candles are stored.";
        write_report(output_path, report);
        curl_global_cleanup();
        std::cout << "KUCOIN_2Y_OHLCV_STATUS=" << report["status"]
                  << " PASS=" << passed << "/9 PARTIAL=" << partial
                  << "/9 FAILED=" << failed << "/9\n";
        return failed == 9U ? 2 : 0;
    } catch (const std::exception& error) {
        report["status"] = "FAILED";
        report["errors"].push_back(error.what());
        try { write_report(output_path, report); } catch (...) {}
        curl_global_cleanup();
        std::cerr << "KUCOIN_2Y_OHLCV_FATAL=" << error.what() << '\n';
        return 2;
    }
}
