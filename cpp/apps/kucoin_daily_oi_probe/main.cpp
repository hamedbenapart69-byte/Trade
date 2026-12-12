#include "cfss/kucoin_provider.hpp"
#include "cfss/hash.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace {
using json = nlohmann::json;

std::int64_t days_between(std::int64_t a, std::int64_t b) {
    return (b - a) / cfss::kucoin::kDayMs;
}
}

int main() {
    constexpr const char* symbols[] = {
        "BTC", "ETH", "SOL", "BNB", "XRP", "DOGE", "ADA", "LINK", "AVAX"
    };
    const auto now = cfss::kucoin::now_ms();
    const auto start = now - 31LL * cfss::kucoin::kDayMs;
    const auto end = now;
    json report = {
        {"artifact_type", "cfss_kucoin_daily_oi_live_probe_v1"},
        {"generated_at_utc", cfss::kucoin::utc_iso(now)},
        {"provider_id", "kucoin"},
        {"endpoint", "https://api.kucoin.com/api/ua/v1/market/open-interest"},
        {"interval", "1day"},
        {"window_start_ms", start},
        {"window_end_ms", end},
        {"official_documented_retention_days", 70},
        {"official_documented_history_start", "2025-12-29"},
        {"account_required", false},
        {"authentication_required", false},
        {"raw_data_persisted", false},
        {"production_eligible", false},
        {"geography_status", "NOT_PROVIDER_CONFIRMED"},
        {"license_status", "OWNER_REVIEW_REQUIRED"},
        {"order_execution_enabled", false},
        {"symbols", json::array()},
        {"status", "DEGRADED"}
    };

    try {
        const auto contracts = cfss::kucoin::fetch_active_contracts();
        for (const char* base : symbols) {
            json item = {
                {"canonical_symbol", base},
                {"status", "FAILED"},
                {"row_count", 0},
                {"unique_timestamp_count", 0},
                {"duplicate_timestamp_count", 0},
                {"coverage_days", 0},
                {"gap_count_gt_36h", 0}
            };
            try {
                const auto contract = cfss::kucoin::find_contract(contracts, base);
                if (!contract) {
                    item["status"] = "CONTRACT_NOT_FOUND";
                    report["symbols"].push_back(item);
                    continue;
                }
                item["provider_instrument_id"] = contract->symbol;
                const auto url = cfss::kucoin::open_interest_daily_request_url(
                    *contract, start, end, 100U);
                const auto rows = cfss::kucoin::request_data(url);
                const auto normalized = cfss::kucoin::parse_open_interest_daily_rows(
                    rows, *contract, start, end, cfss::kucoin::utc_iso(now));
                std::vector<std::int64_t> timestamps;
                timestamps.reserve(normalized.size());
                for (const auto& row : normalized) {
                    timestamps.push_back(row.at("timestamp_ms").get<std::int64_t>());
                }
                std::sort(timestamps.begin(), timestamps.end());
                const auto unique_end = std::unique(timestamps.begin(), timestamps.end());
                const auto unique_count = static_cast<std::size_t>(std::distance(timestamps.begin(), unique_end));
                std::size_t gaps = 0U;
                for (std::size_t i = 1U; i < unique_count; ++i) {
                    if (timestamps[i] - timestamps[i - 1U] > 36LL * 60LL * 60LL * 1000LL) ++gaps;
                }
                const auto span_days = unique_count >= 2U
                    ? static_cast<double>(days_between(timestamps.front(), timestamps[unique_count - 1U]))
                    : 0.0;
                item["row_count"] = rows.size();
                item["unique_timestamp_count"] = unique_count;
                item["duplicate_timestamp_count"] = rows.size() - unique_count;
                item["coverage_days"] = span_days;
                item["gap_count_gt_36h"] = gaps;
                item["first_timestamp_ms"] = unique_count ? json(timestamps.front()) : json(nullptr);
                item["last_timestamp_ms"] = unique_count ? json(timestamps[unique_count - 1U]) : json(nullptr);
                item["schema_valid"] = normalized.size() == rows.size();
                item["sample_payload_sha256"] = cfss::sha256_hex(normalized.dump());
                item["status"] = unique_count >= 30U && span_days >= 29.0 &&
                    gaps == 0U && rows.size() == unique_count ? "PASS" : "DEGRADED";
            } catch (const std::exception& ex) {
                item["error"] = ex.what();
            }
            report["symbols"].push_back(std::move(item));
        }
    } catch (const std::exception& ex) {
        report["fatal_error"] = ex.what();
    }

    std::size_t passed = 0U;
    for (const auto& item : report["symbols"]) {
        if (item.value("status", std::string{}) == "PASS") ++passed;
    }
    report["passed_symbols"] = passed;
    report["failed_symbols"] = 9U - passed;
    report["target_symbols"] = 9;
    report["status"] = passed == 9U ? "PASS" : "DEGRADED";
    report["interpretation"] =
        "Live public endpoint coverage only. This probe does not qualify KuCoin for production: "
        "terms/geographic eligibility remain unverified, and USD notional is unavailable in this endpoint "
        "response until aligned price-based derivation is separately implemented and tested.";

    const std::filesystem::path output{"kucoin-daily-oi-probe.json"};
    std::ofstream stream(output, std::ios::binary | std::ios::trunc);
    if (!stream) {
        std::cerr << "cannot_write_kucoin_daily_oi_probe\n";
        return 2;
    }
    stream << report.dump(2) << '\n';
    stream.close();
    std::cout << report.dump() << '\n';
    return passed == 9U ? 0 : 1;
}
