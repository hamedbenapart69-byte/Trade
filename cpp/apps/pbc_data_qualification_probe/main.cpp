#include "cfss/okx_provider.hpp"
#include "cfss/atomic_file.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <thread>
#include <vector>
#include <utility>

using json = nlohmann::json;

namespace {
constexpr std::int64_t kHourMs = 3'600'000LL;
constexpr std::int64_t kDayMs = 86'400'000LL;
constexpr std::int64_t kYearMs = 365LL * kDayMs;

std::optional<std::int64_t> as_timestamp(const json& value) {
    try {
        if (value.is_number_integer()) return value.get<std::int64_t>();
        if (value.is_string()) return std::stoll(value.get<std::string>());
    } catch (...) {}
    return std::nullopt;
}

std::optional<double> as_number(const json& value) {
    try {
        double out = 0.0;
        if (value.is_number()) out = value.get<double>();
        else if (value.is_string()) out = std::stod(value.get<std::string>());
        else return std::nullopt;
        if (std::isfinite(out)) return out;
    } catch (...) {}
    return std::nullopt;
}

std::string as_string(const json& value) {
    if (value.is_string()) return value.get<std::string>();
    if (value.is_number_integer()) return std::to_string(value.get<std::int64_t>());
    return {};
}

struct Coverage {
    std::string provider_id{"okx"};
    std::string instrument_id;
    std::string field;
    std::string status{"UNAVAILABLE"};
    std::size_t rows{};
    std::int64_t first_timestamp_ms{};
    std::int64_t last_timestamp_ms{};
    double coverage_days{};
    double expected_hourly_coverage{};
    double latest_age_hours{};
    double median_interval_hours{};
    double max_gap_hours{};
    std::size_t gaps_over_one_hour{};
    std::string error;
};

Coverage summarize(const std::string& instrument_id, const std::string& field,
                   const std::map<std::int64_t, json>& rows,
                   std::int64_t start_ms, std::int64_t end_ms) {
    Coverage out{};
    out.instrument_id = instrument_id;
    out.field = field;
    out.rows = rows.size();
    if (rows.size() < 2U) {
        out.status = "INSUFFICIENT_ROWS";
        return out;
    }

    out.first_timestamp_ms = rows.begin()->first;
    out.last_timestamp_ms = rows.rbegin()->first;
    out.coverage_days = static_cast<double>(out.last_timestamp_ms - out.first_timestamp_ms) /
                        static_cast<double>(kDayMs);
    const double expected = static_cast<double>(end_ms - start_ms) / static_cast<double>(kHourMs);
    if (expected > 0.0) out.expected_hourly_coverage = static_cast<double>(rows.size()) / expected;
    out.latest_age_hours = static_cast<double>(end_ms - out.last_timestamp_ms) /
                           static_cast<double>(kHourMs);

    std::vector<std::int64_t> gaps;
    auto previous = rows.begin()->first;
    for (auto it = std::next(rows.begin()); it != rows.end(); ++it) {
        const auto gap = it->first - previous;
        if (gap > 0) {
            gaps.push_back(gap);
            if (gap > kHourMs) ++out.gaps_over_one_hour;
            out.max_gap_hours = std::max(out.max_gap_hours,
                static_cast<double>(gap) / static_cast<double>(kHourMs));
        }
        previous = it->first;
    }
    if (!gaps.empty()) {
        std::sort(gaps.begin(), gaps.end());
        out.median_interval_hours =
            static_cast<double>(gaps[(gaps.size() - 1U) / 2U]) / static_cast<double>(kHourMs);
    }

    if (out.coverage_days >= 350.0 && out.expected_hourly_coverage >= 0.98 &&
        out.max_gap_hours <= 2.0 && out.latest_age_hours <= 2.0)
        out.status = "ONE_YEAR_COVERAGE_PASS";
    else
        out.status = "PARTIAL_OR_GAPPED";
    return out;
}

std::map<std::int64_t, json> fetch_price_history(
    const std::string& endpoint, const std::string& instrument_id,
    std::int64_t start_ms, std::int64_t end_ms, int max_pages = 120) {
    std::map<std::int64_t, json> rows;
    std::optional<std::int64_t> after;
    std::int64_t previous_oldest = end_ms + 1;
    for (int page = 0; page < max_pages; ++page) {
        std::string path = endpoint + "?instId=" + cfss::okx::encode(instrument_id) +
                           "&bar=1H&limit=100";
        if (after) path += "&after=" + std::to_string(*after);
        const auto payload = cfss::okx::request(path);
        if (!payload.contains("data") || !payload.at("data").is_array() || payload.at("data").empty())
            break;

        std::int64_t oldest = std::numeric_limits<std::int64_t>::max();
        for (const auto& row : payload.at("data")) {
            if (!row.is_array() || row.size() < 6U) continue;
            const auto ts = as_timestamp(row[0]);
            if (!ts || *ts <= 0) continue;
            oldest = std::min(oldest, *ts);
            if (*ts < start_ms || *ts >= end_ms) continue;

            const auto open = as_number(row[1]);
            const auto high = as_number(row[2]);
            const auto low = as_number(row[3]);
            const auto close = as_number(row[4]);
            const auto confirm = as_string(row[5]);
            if (!open || !high || !low || !close || confirm != "1" ||
                *open <= 0.0 || *high <= 0.0 || *low <= 0.0 || *close <= 0.0 ||
                *high < std::max({*open, *low, *close}) ||
                *low > std::min({*open, *high, *close}) ||
                *ts % kHourMs != 0 || *ts + kHourMs > end_ms) continue;

            rows[*ts] = {{"timestamp_ms", *ts}};
        }

        if (oldest == std::numeric_limits<std::int64_t>::max() ||
            oldest >= previous_oldest || oldest <= start_ms) break;
        previous_oldest = oldest;
        after = oldest;
        // محدودسازی محافظه‌کارانهٔ نرخ درخواست بین صفحات.
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    return rows;
}

json coverage_json(const Coverage& c) {
    return {
        {"provider_id", c.provider_id}, {"instrument_id", c.instrument_id},
        {"field", c.field}, {"status", c.status}, {"rows", c.rows},
        {"first_timestamp_ms", c.first_timestamp_ms},
        {"last_timestamp_ms", c.last_timestamp_ms},
        {"coverage_days", c.coverage_days},
        {"expected_hourly_coverage", c.field == "funding_rate" ? json(nullptr) : json(c.expected_hourly_coverage)},
        {"latest_age_hours", c.latest_age_hours},
        {"median_interval_hours", c.median_interval_hours},
        {"max_gap_hours", c.max_gap_hours},
        {"gaps_over_one_hour", c.field == "funding_rate" ? json(nullptr) : json(c.gaps_over_one_hour)},
        {"error", c.error}
    };
}

json read_json(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("pbc_input_open_failed");
    auto value = json::parse(input);
    if (!value.is_object()) throw std::runtime_error("pbc_input_root_invalid");
    return value;
}
}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: pbc_data_qualification_probe <l1-market-data.json> <pbc-coverage.json>\n";
        return 2;
    }

    bool curl_initialized = false;
    try {
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
            throw std::runtime_error("curl_global_init_failed");
        curl_initialized = true;

        const auto l1 = read_json(argv[1]);
        if (!l1.contains("window") || !l1.at("window").contains("end_ms") ||
            !l1.at("window").at("end_ms").is_number_integer() ||
            !l1.contains("instruments") || !l1.at("instruments").is_array())
            throw std::runtime_error("pbc_l1_contract_missing_window_or_instruments");

        const auto end_ms = l1.at("window").at("end_ms").get<std::int64_t>();
        const auto start_ms = end_ms - kYearMs;
        json funding_results = json::array();
        json mark_results = json::array();
        json index_results = json::array();

        for (const auto& row : l1.at("instruments")) {
            const auto base = row.value("base", std::string{});
            const auto instrument_id = row.value("instrument_id", std::string{});
            const auto quote = row.value("quote", std::string{"USDT"});
            if (base.empty() || instrument_id.empty()) continue;

            // دریافت یک‌سالهٔ funding با timestamp واقعی settlement؛ بدون فرض دورهٔ ثابت.
            try {
                cfss::okx::Instrument instrument{};
                instrument.id = instrument_id;
                instrument.base = base;
                instrument.quote = quote;
                const auto funding = cfss::okx::fetch_funding(instrument, start_ms, end_ms);
                std::map<std::int64_t, json> indexed;
                for (const auto& item : funding) {
                    const auto ts = as_timestamp(item.value("timestamp_ms", json{}));
                    if (ts && *ts >= start_ms && *ts < end_ms) indexed[*ts] = item;
                }
                auto c = summarize(instrument_id, "funding_rate", indexed, start_ms, end_ms);
                c.status = c.coverage_days >= 350.0 ? "ONE_YEAR_FUNDING_OBSERVED" : "PARTIAL_FUNDING_HISTORY";
                funding_results.push_back(coverage_json(c));
            } catch (const std::exception& error) {
                Coverage c{};
                c.instrument_id = instrument_id;
                c.field = "funding_rate";
                c.status = "FETCH_FAILED";
                c.error = error.what();
                funding_results.push_back(coverage_json(c));
            }

            // برای بررسی اولیه، mark/index را برای تمام ۹ دارایی می‌خوانیم؛ فقط پوشش ذخیره می‌شود.
            try {
                const auto mark = fetch_price_history(
                    "/api/v5/market/history-mark-price-candles",
                    instrument_id, start_ms, end_ms);
                mark_results.push_back(coverage_json(
                    summarize(instrument_id, "mark_price", mark, start_ms, end_ms)));
            } catch (const std::exception& error) {
                Coverage c{};
                c.instrument_id = instrument_id;
                c.field = "mark_price";
                c.status = "FETCH_FAILED";
                c.error = error.what();
                mark_results.push_back(coverage_json(c));
            }

            try {
                const auto index_id = base + "-" + quote;
                const auto index = fetch_price_history(
                    "/api/v5/market/history-index-candles",
                    index_id, start_ms, end_ms);
                index_results.push_back(coverage_json(
                    summarize(index_id, "index_price", index, start_ms, end_ms)));
            } catch (const std::exception& error) {
                Coverage c{};
                c.instrument_id = base + "-" + quote;
                c.field = "index_price";
                c.status = "FETCH_FAILED";
                c.error = error.what();
                index_results.push_back(coverage_json(c));
            }
        }

        const json output{
            {"schema_version", "1.0.0"},
            {"artifact_type", "cfss_pbc_basis_data_qualification_v1"},
            {"status", "DIAGNOSTIC_ONLY"},
            {"window", {{"start_ms", start_ms}, {"end_ms", end_ms}, {"target_days", 365}}},
            {"funding_history", funding_results},
            {"mark_price_history", mark_results},
            {"index_price_history", index_results},
            {"raw_market_data_persisted", false},
            {"strategy_backtest_run", false},
            {"actionable", false},
            {"signals_enabled", false},
            {"order_execution_enabled", false},
            {"production_eligible", false}
        };

        cfss::write_file_atomic(argv[2], output.dump(2) + "\n", true);
        for (const auto& group : {std::make_pair("FUNDING", funding_results),
                                  std::make_pair("MARK", mark_results),
                                  std::make_pair("INDEX", index_results)}) {
            for (const auto& item : group.second) {
                std::cout << group.first << " " << item.value("instrument_id", std::string{})
                          << " status=" << item.value("status", std::string{})
                          << " rows=" << item.value("rows", std::size_t{0})
                          << " days=" << item.value("coverage_days", 0.0)
                          << " gap_h=" << item.value("max_gap_hours", 0.0)
                          << " error=" << item.value("error", std::string{}) << '\n';
            }
        }
        std::cout << "PBC_DATA_QUALIFICATION=DIAGNOSTIC_ONLY\n";
        std::cout << "PBC_RAW_MARKET_DATA_PERSISTED=false\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "PBC_DATA_PROBE_ERROR=" << error.what() << '\n';
        if (curl_initialized) curl_global_cleanup();
        return 1;
    }
}
