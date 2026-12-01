#include "cfss/kucoin_provider.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace {
using json = nlohmann::json;
using cfss::kucoin::Bundle;

constexpr std::int64_t kHourMs = 3'600'000LL;
constexpr std::int64_t kDayMs = 86'400'000LL;

struct SeriesPolicy {
    std::size_t minimum_rows;
    double minimum_coverage_days;
    std::int64_t maximum_gap_ms;
    std::int64_t maximum_age_ms;
};

json summarize_series(const json& rows, std::int64_t now_ms,
                      const SeriesPolicy& policy) {
    std::vector<std::int64_t> timestamps;
    if (rows.is_array()) {
        for (const auto& row : rows) {
            if (!row.is_object() || !row.contains("timestamp_ms") ||
                !row.at("timestamp_ms").is_number_integer()) continue;
            const auto timestamp = row.at("timestamp_ms").get<std::int64_t>();
            if (timestamp > 0 && timestamp <= now_ms) timestamps.push_back(timestamp);
        }
    }
    std::sort(timestamps.begin(), timestamps.end());
    const auto unique_end = std::unique(timestamps.begin(), timestamps.end());
    const std::size_t unique_count = static_cast<std::size_t>(
        std::distance(timestamps.begin(), unique_end));
    timestamps.erase(unique_end, timestamps.end());

    const std::size_t parsed_rows = rows.is_array() ? rows.size() : 0U;
    const std::size_t duplicate_rows_after_normalization = parsed_rows >= unique_count
        ? parsed_rows - unique_count : 0U;
    const std::int64_t first = timestamps.empty() ? 0 : timestamps.front();
    const std::int64_t last = timestamps.empty() ? 0 : timestamps.back();
    std::int64_t maximum_gap = 0;
    for (std::size_t i = 1; i < timestamps.size(); ++i) {
        maximum_gap = std::max(maximum_gap, timestamps[i] - timestamps[i - 1U]);
    }
    const double coverage_days = timestamps.size() < 2U ? 0.0 :
        static_cast<double>(last - first) / static_cast<double>(kDayMs);
    const std::int64_t latest_age_ms = last > 0 ? now_ms - last :
        std::numeric_limits<std::int64_t>::max();

    const bool enough_rows = unique_count >= policy.minimum_rows;
    const bool enough_history = coverage_days >= policy.minimum_coverage_days;
    const bool gap_ok = maximum_gap <= policy.maximum_gap_ms;
    const bool fresh = latest_age_ms >= 0 && latest_age_ms <= policy.maximum_age_ms;
    const bool pass = enough_rows && enough_history && gap_ok && fresh;

    std::string reason = "PASS";
    if (!enough_rows) reason = "INSUFFICIENT_ROWS";
    else if (!enough_history) reason = "INSUFFICIENT_HISTORY_SPAN";
    else if (!gap_ok) reason = "GAP_EXCEEDS_LIMIT";
    else if (!fresh) reason = "LATEST_OBSERVATION_STALE";

    return {
        {"status", pass ? "PASS" : "FAIL"},
        {"reason", reason},
        {"row_count", unique_count},
        {"duplicate_rows_after_normalization", duplicate_rows_after_normalization},
        {"deduplication_applied", true},
        {"first_timestamp_ms", first > 0 ? json(first) : json(nullptr)},
        {"last_timestamp_ms", last > 0 ? json(last) : json(nullptr)},
        {"coverage_days", coverage_days},
        {"maximum_gap_ms", maximum_gap},
        {"latest_age_ms", latest_age_ms == std::numeric_limits<std::int64_t>::max()
            ? json(nullptr) : json(latest_age_ms)},
        {"minimum_rows_required", policy.minimum_rows},
        {"minimum_coverage_days_required", policy.minimum_coverage_days},
        {"maximum_gap_ms_allowed", policy.maximum_gap_ms},
        {"maximum_age_ms_allowed", policy.maximum_age_ms}
    };
}

json inspect_bundle(const Bundle& bundle, std::int64_t now_ms) {
    const auto candles = summarize_series(
        bundle.candles, now_ms,
        SeriesPolicy{160U, 6.5, 2LL * kHourMs, 2LL * kHourMs});
    const auto funding = summarize_series(
        bundle.funding, now_ms,
        SeriesPolicy{60U, 27.0, 24LL * kHourMs, 16LL * kHourMs});
    const auto oi = summarize_series(
        bundle.open_interest, now_ms,
        SeriesPolicy{150U, 6.5, 2LL * kHourMs, 2LL * kHourMs});

    const bool no_field_errors = bundle.errors.is_array() && bundle.errors.empty();
    const bool pass = no_field_errors &&
                      candles.value("status", std::string{}) == "PASS" &&
                      funding.value("status", std::string{}) == "PASS" &&
                      oi.value("status", std::string{}) == "PASS";

    return {
        {"canonical_symbol", bundle.contract.base + "USDT"},
        {"provider_instrument_id", bundle.contract.symbol},
        {"contract_quote_currency", bundle.contract.quote},
        {"contract_settle_currency", bundle.contract.settle},
        {"contract_multiplier", bundle.contract.multiplier},
        {"turnover_24h_quote", bundle.contract.turnover_24h_quote},
        {"turnover_24h_quote_currency", bundle.contract.quote},
        {"ohlcv", candles},
        {"funding_history", funding},
        {"open_interest_hourly", oi},
        {"open_interest_notional_status", "UNAVAILABLE_NO_ALIGNED_USD_MARK_PRICE"},
        {"status", pass ? "PASS" : "DEGRADED"},
        {"field_errors_count", bundle.errors.is_array() ? bundle.errors.size() : 1U},
        {"errors", bundle.errors}
    };
}

void write_report(const std::filesystem::path& path, const json& report) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) throw std::runtime_error("probe_output_open_failed");
    output << report.dump(2) << '\n';
    if (!output) throw std::runtime_error("probe_output_write_failed");
}
} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path universe_path =
        argc > 1 ? argv[1] : "config/universe.json";
    const std::filesystem::path output_path =
        argc > 2 ? argv[2] : "kucoin-perpetual-bundle-probe.json";

    json report = {
        {"schema_version", "1.0.0"},
        {"artifact_type", "cfss_kucoin_perpetual_bundle_live_probe_v1"},
        {"provider_id", "kucoin"},
        {"generated_at_utc", cfss::kucoin::utc_iso(cfss::kucoin::now_ms())},
        {"access_mode", "PUBLIC_MARKET_DATA_NO_AUTHENTICATION"},
        {"history_windows", {
            {"ohlcv", "7d_1h_closed_candles"},
            {"funding_history", "30d_settlement_observations"},
            {"open_interest", "7d_1h_snapshots"}
        }},
        {"production_eligible", false},
        {"license_status", "OWNER_REVIEW_REQUIRED"},
        {"geography_status", "GITHUB_ACTIONS_LIVE_ONLY_NOT_PROVIDER_CONFIRMED"},
        {"open_interest_notional_status", "UNAVAILABLE"},
        {"raw_market_data_persisted", false},
        {"order_execution_enabled", false},
        {"target_assets", 0},
        {"passed_assets", 0},
        {"failed_assets", 0},
        {"assets", json::array()},
        {"errors", json::array()}
    };

    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        report["errors"].push_back("curl_global_init_failed");
        report["status"] = "FAILED";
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
        const auto end_ms = (now / kHourMs) * kHourMs;
        const auto candle_start_ms = end_ms - 7LL * kDayMs;
        const auto funding_start_ms = end_ms - 30LL * kDayMs;
        const auto oi_start_ms = end_ms - 7LL * kDayMs;
        report["target_assets"] = universe.at("assets").size();

        for (const auto& asset : universe.at("assets")) {
            const std::string base = asset.value("base_symbol", std::string{});
            json item = {
                {"canonical_symbol", base + "USDT"},
                {"status", "FAILED"},
                {"errors", json::array()}
            };
            try {
                const auto contract = cfss::kucoin::find_contract(contracts, base);
                if (!contract) {
                    item["errors"].push_back("kucoin_linear_usdt_perpetual_contract_not_found");
                } else {
                    const auto bundle = cfss::kucoin::fetch_bundle(
                        *contract, candle_start_ms, end_ms,
                        funding_start_ms, oi_start_ms);
                    item = inspect_bundle(bundle, now);
                }
            } catch (const std::exception& error) {
                item["errors"].push_back(std::string{"bundle_exception:"} + error.what());
            }

            if (item.value("status", std::string{}) == "PASS") {
                report["passed_assets"] = report["passed_assets"].get<std::size_t>() + 1U;
            } else {
                report["failed_assets"] = report["failed_assets"].get<std::size_t>() + 1U;
            }
            report["assets"].push_back(std::move(item));
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }

        const bool pass = report["passed_assets"].get<std::size_t>() == 9U &&
                          report["failed_assets"].get<std::size_t>() == 0U;
        report["status"] = pass ? "PASS" : "DEGRADED";
        report["interpretation"] =
            "Live public KuCoin derivatives endpoint coverage only. This probe does not qualify "
            "KuCoin for production. OHLCV and funding are venue-specific REAL observations; "
            "hourly OI is limited to seven days and OI USD notional remains UNAVAILABLE. "
            "License and geographic eligibility require separate verification.";
        write_report(output_path, report);
        curl_global_cleanup();
        std::cout << "KUCOIN_BUNDLE_STATUS=" << report["status"]
                  << " PASSED=" << report["passed_assets"] << "/9"
                  << " FAILED=" << report["failed_assets"] << "/9\n";
        return pass ? 0 : 2;
    } catch (const std::exception& error) {
        report["errors"].push_back(error.what());
        report["status"] = "FAILED";
        try { write_report(output_path, report); } catch (...) {}
        curl_global_cleanup();
        std::cerr << "KUCOIN_BUNDLE_FATAL=" << error.what() << '\n';
        return 2;
    }
}
