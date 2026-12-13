#pragma once

#include <algorithm>
#include <chrono>
#include <ctime>
#include <limits>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include "cfss/provider_resilience.hpp"

namespace cfss::kucoin {

using json = nlohmann::json;
constexpr std::int64_t kHourMs = 3'600'000LL;
constexpr std::int64_t kDayMs = 86'400'000LL;
// Conservative page size: live 500-hour pages returned about 200 rows, leaving
// ~300-hour holes. Official KuCoin docs differ by API generation (200 vs 500).
// 180 hours stays below the empirically observed effective cap.
constexpr std::int64_t kCandlePageHours = 180LL;
constexpr std::int64_t kCandlePageSpanMs = kCandlePageHours * kHourMs;

inline std::vector<std::pair<std::int64_t, std::int64_t>> candle_page_windows(
    std::int64_t start_ms, std::int64_t end_ms) {
    if (start_ms <= 0 || end_ms <= start_ms)
        throw std::invalid_argument("kucoin_candle_window_invalid");
    std::vector<std::pair<std::int64_t, std::int64_t>> windows;
    for (std::int64_t cursor = start_ms; cursor < end_ms;) {
        const auto page_end = std::min(end_ms, cursor + kCandlePageSpanMs);
        windows.emplace_back(cursor, page_end);
        cursor = page_end;
    }
    return windows;
}

struct HttpResponse {
    CURLcode transport{CURLE_FAILED_INIT};
    long status{0};
    std::string body;
};

inline std::size_t write_body(char* data, std::size_t size, std::size_t count, void* user_data) {
    const auto bytes = size * count;
    static_cast<std::string*>(user_data)->append(data, bytes);
    return bytes;
}

inline HttpResponse get(const std::string& url, long timeout_seconds = 25L) {
    HttpResponse response;
    CURL* handle = curl_easy_init();
    if (!handle) return response;
    curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, write_body);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, &response.body);
    curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(handle, CURLOPT_TIMEOUT, timeout_seconds);
    curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(handle, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(handle, CURLOPT_USERAGENT, "CFSS-V21-public-market-data/1.0");
    response.transport = curl_easy_perform(handle);
    curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &response.status);
    curl_easy_cleanup(handle);
    return response;
}

inline std::string string_value(const json& value) {
    if (value.is_string()) return value.get<std::string>();
    if (value.is_number()) return value.dump();
    return {};
}

inline double number_value(const json& value) {
    try {
        if (value.is_number()) return value.get<double>();
        if (value.is_string()) return std::stod(value.get<std::string>());
    } catch (...) {}
    return std::numeric_limits<double>::quiet_NaN();
}

inline std::int64_t integer_value(const json& value) {
    try {
        if (value.is_number_integer()) return value.get<std::int64_t>();
        if (value.is_number()) return static_cast<std::int64_t>(value.get<double>());
        if (value.is_string()) return std::stoll(value.get<std::string>());
    } catch (...) {}
    return 0;
}

inline std::int64_t now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

inline std::string utc_iso(std::int64_t timestamp_ms) {
    const std::time_t seconds = static_cast<std::time_t>(timestamp_ms / 1000LL);
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &seconds);
#else
    gmtime_r(&seconds, &tm);
#endif
    char buffer[32]{};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%S", &tm);
    return std::string(buffer) + "Z";
}

inline json request_data(const std::string& url, long timeout_seconds = 25L) {
    auto& breaker = cfss::resilience::kucoin_circuit_breaker();
    if (!breaker.allow_request()) throw std::runtime_error("kucoin_circuit_open");
    std::string last_error = "kucoin_request_failed";
    for (int attempt = 0; attempt < 3; ++attempt) {
        try {
            const auto response = get(url, timeout_seconds);
            if (response.transport != CURLE_OK || response.status != 200) {
                last_error = "kucoin_http_or_transport_error status=" +
                    std::to_string(response.status) + " transport=" +
                    curl_easy_strerror(response.transport);
                if (attempt < 2)
                    std::this_thread::sleep_for(std::chrono::milliseconds(250 * (attempt + 1)));
                continue;
            }
            const auto payload = json::parse(response.body);
            if (!payload.is_object() || string_value(payload.value("code", json{})) != "200000" ||
                !payload.contains("data")) {
                last_error = "kucoin_api_payload_invalid code=" +
                    string_value(payload.value("code", json{}));
                if (attempt < 2)
                    std::this_thread::sleep_for(std::chrono::milliseconds(250 * (attempt + 1)));
                continue;
            }
            breaker.record_success();
            return payload.at("data");
        } catch (const std::exception& e) {
            last_error = e.what();
            if (attempt < 2)
                std::this_thread::sleep_for(std::chrono::milliseconds(250 * (attempt + 1)));
        }
    }
    breaker.record_failure();
    throw std::runtime_error(last_error);
}

struct Contract {
    std::string symbol;
    std::string base;
    std::string base_currency;
    std::string quote{"USDT"};
    std::string settle{"USDT"};
    double multiplier{0.0};
    double tick_size{0.0};
    double lot_size{0.0};
    double min_size{0.0};
    double turnover_24h_quote{0.0};
    std::int64_t listing_time_ms{0};
};

struct Bundle {
    Contract contract;
    json candles{json::array()};
    json funding{json::array()};
    json open_interest{json::array()};
    json open_interest_daily{json::array()};
    json errors = json::array(); // Keep schema error entries flat strings.
};

inline std::string canonical_base(const std::string& base_currency) {
    return base_currency == "XBT" ? "BTC" : base_currency;
}

inline std::optional<Contract> parse_contract(const json& row) {
    if (!row.is_object()) return std::nullopt;
    const auto symbol = string_value(row.value("symbol", json{}));
    const auto base_currency = string_value(row.value("baseCurrency", json{}));
    const auto quote = string_value(row.value("quoteCurrency", json{}));
    const auto settle = string_value(row.value("settleCurrency", json{}));
    const auto status = string_value(row.value("status", json{}));
    const bool inverse = row.value("isInverse", true);
    const bool expired = row.contains("expireDate") && !row.at("expireDate").is_null();
    const double multiplier = number_value(row.value("multiplier", json{}));
    const double tick_size = number_value(row.value("tickSize", json{}));
    const double lot_size = number_value(row.value("lotSize", json{}));
    const double turnover = number_value(row.value("turnoverOf24h", json{}));
    const auto listing_time = integer_value(row.value("firstOpenDate", json{}));
    if (symbol.empty() || base_currency.empty() || quote != "USDT" || settle != "USDT" ||
        status != "Open" || inverse || expired || !std::isfinite(multiplier) ||
        multiplier <= 0.0 || !std::isfinite(tick_size) || tick_size <= 0.0 ||
        !std::isfinite(lot_size) || lot_size <= 0.0 ||
        !std::isfinite(turnover) || turnover <= 0.0 || listing_time <= 0) {
        return std::nullopt;
    }
    Contract contract;
    contract.symbol = symbol;
    contract.base_currency = base_currency;
    contract.base = canonical_base(base_currency);
    contract.quote = quote;
    contract.settle = settle;
    contract.multiplier = multiplier;
    contract.tick_size = tick_size;
    contract.lot_size = lot_size;
    contract.min_size = lot_size;
    if (row.contains("minOrderQty")) {
        const auto minimum = number_value(row.at("minOrderQty"));
        if (std::isfinite(minimum) && minimum > 0.0) contract.min_size = minimum;
    }
    contract.turnover_24h_quote = turnover;
    contract.listing_time_ms = listing_time;
    return contract;
}

inline std::vector<Contract> parse_active_contracts(const json& data) {
    std::vector<Contract> contracts;
    if (data.is_array()) {
        for (const auto& row : data) {
            const auto contract = parse_contract(row);
            if (contract) contracts.push_back(*contract);
        }
    } else if (data.is_object()) {
        const auto contract = parse_contract(data);
        if (contract) contracts.push_back(*contract);
    } else {
        throw std::runtime_error("kucoin_active_contracts_shape_invalid");
    }
    return contracts;
}

inline std::vector<Contract> fetch_active_contracts() {
    const auto data = request_data("https://api-futures.kucoin.com/api/v1/contracts/active");
    return parse_active_contracts(data);
}

inline std::optional<Contract> find_contract(const std::vector<Contract>& contracts,
                                             const std::string& canonical_symbol) {
    const auto wanted = canonical_symbol == "BTC" ? "XBT" : canonical_symbol;
    const Contract* best = nullptr;
    for (const auto& contract : contracts) {
        if (contract.base_currency != wanted) continue;
        if (!best || contract.turnover_24h_quote > best->turnover_24h_quote) best = &contract;
    }
    if (!best) return std::nullopt;
    return *best;
}

inline const std::vector<Contract>& active_contracts_cached() {
    static const std::vector<Contract> contracts = fetch_active_contracts();
    return contracts;
}

inline std::optional<Contract> find_contract(const std::string& canonical_symbol) {
    return find_contract(active_contracts_cached(), canonical_symbol);
}

inline json parse_candle_rows(const json& rows, const Contract& contract,
                              std::int64_t start_ms, std::int64_t end_ms,
                              const std::string& retrieved_at) {
    if (!rows.is_array()) throw std::runtime_error("kucoin_kline_rows_not_array");
    std::map<std::int64_t, json> ordered;
    for (const auto& row : rows) {
        if (!row.is_array() || row.size() < 7U) continue;
        const auto ts = integer_value(row[0]);
        const double open = number_value(row[1]);
        const double high = number_value(row[2]);
        const double low = number_value(row[3]);
        const double close = number_value(row[4]);
        const double volume_contracts = number_value(row[5]);
        const double turnover_quote = number_value(row[6]);
        if (ts <= 0 || ts < start_ms || ts >= end_ms || ts + kHourMs > end_ms ||
            !std::isfinite(open) || !std::isfinite(high) || !std::isfinite(low) ||
            !std::isfinite(close) || !std::isfinite(volume_contracts) ||
            !std::isfinite(turnover_quote) || open <= 0.0 || high <= 0.0 ||
            low <= 0.0 || close <= 0.0 || high < low || high < open || high < close ||
            low > open || low > close || volume_contracts < 0.0 || turnover_quote < 0.0) {
            continue;
        }
        ordered[ts] = {
            {"timestamp_ms", ts}, {"open", open}, {"high", high}, {"low", low},
            {"close", close}, {"volume", volume_contracts}, {"closed", true},
            {"retrieved_at_utc", retrieved_at}, {"volume_unit", "contracts"},
            {"volume_base", volume_contracts * contract.multiplier},
            {"volume_base_currency", contract.base}, {"volume_quote", turnover_quote},
            {"volume_quote_currency", "USDT"}, {"price_currency", "USDT"}
        };
    }
    json result = json::array();
    for (const auto& [ts, candle] : ordered) {
        (void)ts;
        result.push_back(candle);
    }
    return result;
}

inline json summarize_hourly_candle_coverage(const json& candles,
                                                   std::int64_t start_ms,
                                                   std::int64_t end_ms,
                                                   std::int64_t now_timestamp_ms,
                                                   double minimum_coverage_pct = 98.0,
                                                   std::int64_t maximum_gap_ms = 2LL * kHourMs) {
    if (!candles.is_array() || start_ms <= 0 || end_ms <= start_ms ||
        start_ms % kHourMs != 0 || end_ms % kHourMs != 0 ||
        now_timestamp_ms < end_ms || minimum_coverage_pct <= 0.0 ||
        minimum_coverage_pct > 100.0 || maximum_gap_ms < kHourMs) {
        throw std::invalid_argument("kucoin_hourly_coverage_arguments_invalid");
    }

    std::vector<std::int64_t> timestamps;
    std::size_t invalid_rows = 0U;
    for (const auto& row : candles) {
        if (!row.is_object() || !row.contains("timestamp_ms") ||
            !row.at("timestamp_ms").is_number_integer()) {
            ++invalid_rows;
            continue;
        }
        const auto ts = row.at("timestamp_ms").get<std::int64_t>();
        if (ts < start_ms || ts + kHourMs > end_ms || ts % kHourMs != 0) {
            ++invalid_rows;
            continue;
        }
        timestamps.push_back(ts);
    }

    std::sort(timestamps.begin(), timestamps.end());
    const auto unique_end = std::unique(timestamps.begin(), timestamps.end());
    const auto unique_count = static_cast<std::size_t>(
        std::distance(timestamps.begin(), unique_end));
    const auto duplicate_count = timestamps.size() - unique_count;
    timestamps.erase(unique_end, timestamps.end());

    const auto expected_slots = static_cast<std::size_t>((end_ms - start_ms) / kHourMs);
    const auto first_ms = timestamps.empty() ? 0LL : timestamps.front();
    const auto last_ms = timestamps.empty() ? 0LL : timestamps.back();
    std::int64_t maximum_observed_gap_ms = 0LL;
    std::size_t missing_hour_slots = 0U;
    for (std::size_t i = 1U; i < timestamps.size(); ++i) {
        const auto gap = timestamps[i] - timestamps[i - 1U];
        maximum_observed_gap_ms = std::max(maximum_observed_gap_ms, gap);
        if (gap > kHourMs) {
            missing_hour_slots += static_cast<std::size_t>(gap / kHourMs - 1LL);
        }
    }

    const auto leading_gap_ms = timestamps.empty() ? end_ms - start_ms : first_ms - start_ms;
    const auto trailing_gap_ms = timestamps.empty() ? end_ms - start_ms :
        end_ms - (last_ms + kHourMs);
    const auto latest_age_ms = timestamps.empty() ? std::numeric_limits<std::int64_t>::max() :
        now_timestamp_ms - (last_ms + kHourMs);
    const double coverage_pct = expected_slots == 0U ? 0.0 :
        std::min(100.0, 100.0 * static_cast<double>(unique_count) /
                        static_cast<double>(expected_slots));
    const double observed_span_days = timestamps.size() < 2U ? 0.0 :
        static_cast<double>(last_ms - first_ms) / static_cast<double>(kDayMs);
    const bool pass = !timestamps.empty() &&
        coverage_pct >= minimum_coverage_pct &&
        leading_gap_ms <= maximum_gap_ms &&
        trailing_gap_ms <= maximum_gap_ms &&
        maximum_observed_gap_ms <= maximum_gap_ms &&
        latest_age_ms >= 0 && latest_age_ms <= maximum_gap_ms;

    std::string reason = "PASS";
    if (timestamps.empty()) reason = "NO_VALID_CANDLES";
    else if (coverage_pct < minimum_coverage_pct) reason = "COVERAGE_BELOW_THRESHOLD";
    else if (leading_gap_ms > maximum_gap_ms) reason = "HISTORY_START_GAP";
    else if (trailing_gap_ms > maximum_gap_ms) reason = "LATEST_CANDLE_GAP";
    else if (maximum_observed_gap_ms > maximum_gap_ms) reason = "INTERNAL_GAP_EXCEEDS_LIMIT";
    else if (latest_age_ms < 0 || latest_age_ms > maximum_gap_ms) reason = "LATEST_CANDLE_STALE";

    return {
        {"status", pass ? "PASS" : "PARTIAL"},
        {"reason", reason},
        {"expected_hour_slots", expected_slots},
        {"unique_hourly_candles", unique_count},
        {"coverage_pct", coverage_pct},
        {"observed_span_days", observed_span_days},
        {"first_timestamp_ms", first_ms > 0 ? json(first_ms) : json(nullptr)},
        {"last_timestamp_ms", last_ms > 0 ? json(last_ms) : json(nullptr)},
        {"leading_gap_ms", leading_gap_ms},
        {"trailing_gap_ms", trailing_gap_ms},
        {"maximum_observed_gap_ms", maximum_observed_gap_ms},
        {"missing_hour_slots", missing_hour_slots},
        {"duplicate_rows", duplicate_count},
        {"invalid_rows", invalid_rows},
        {"latest_age_ms", latest_age_ms == std::numeric_limits<std::int64_t>::max()
            ? json(nullptr) : json(latest_age_ms)},
        {"minimum_coverage_pct_required", minimum_coverage_pct},
        {"maximum_gap_ms_allowed", maximum_gap_ms}
    };
}

inline json fetch_candles(const Contract& contract, std::int64_t start_ms,
                          std::int64_t end_ms) {
    if (start_ms <= 0 || end_ms <= start_ms) throw std::invalid_argument("kucoin_candle_window_invalid");
    const auto retrieved_at = utc_iso(now_ms());
    std::map<std::int64_t, json> merged;
    const auto pages = candle_page_windows(start_ms, end_ms);
    for (std::size_t page_index = 0; page_index < pages.size(); ++page_index) {
        const auto [cursor, page_end] = pages[page_index];
        const auto url = "https://api-futures.kucoin.com/api/v1/kline/query?symbol=" +
            contract.symbol + "&granularity=60&from=" + std::to_string(cursor) +
            "&to=" + std::to_string(page_end);
        const auto rows = request_data(url);
        const auto parsed = parse_candle_rows(rows, contract, cursor, page_end, retrieved_at);
        for (const auto& row : parsed) merged[row.at("timestamp_ms").get<std::int64_t>()] = row;
        if (page_index + 1U < pages.size())
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    json result = json::array();
    for (const auto& [ts, row] : merged) {
        (void)ts;
        result.push_back(row);
    }
    return result;
}

inline json parse_funding_rows(const json& rows, std::int64_t start_ms,
                               std::int64_t end_ms, const std::string& retrieved_at) {
    if (!rows.is_array()) throw std::runtime_error("kucoin_funding_rows_not_array");
    std::map<std::int64_t, json> ordered;
    for (const auto& row : rows) {
        if (!row.is_object()) continue;
        const auto ts = integer_value(row.value("timepoint", json{}));
        const double rate = number_value(row.value("fundingRate", json{}));
        if (ts < start_ms || ts >= end_ms || !std::isfinite(rate)) continue;
        ordered[ts] = {
            {"timestamp_ms", ts}, {"funding_rate", rate}, {"mark_price", nullptr},
            {"retrieved_at_utc", retrieved_at}, {"funding_rate_unit", "fraction"},
            {"mark_price_currency", "USDT"}
        };
    }
    json result = json::array();
    for (const auto& [ts, row] : ordered) {
        (void)ts;
        result.push_back(row);
    }
    return result;
}

inline json fetch_funding(const Contract& contract, std::int64_t start_ms,
                          std::int64_t end_ms) {
    const auto url = "https://api-futures.kucoin.com/api/v1/contract/funding-rates?symbol=" +
        contract.symbol + "&from=" + std::to_string(start_ms) + "&to=" + std::to_string(end_ms);
    const auto rows = request_data(url);
    return parse_funding_rows(rows, start_ms, end_ms, utc_iso(now_ms()));
}

inline json parse_open_interest_rows(const json& rows, const Contract& contract,
                                     std::int64_t start_ms, std::int64_t end_ms,
                                     const std::string& retrieved_at) {
    if (!rows.is_array()) throw std::runtime_error("kucoin_open_interest_rows_not_array");
    std::map<std::int64_t, json> ordered;
    for (const auto& row : rows) {
        if (!row.is_object()) continue;
        const auto ts = integer_value(row.value("ts", json{}));
        const double contracts = number_value(row.value("openInterest", json{}));
        if (ts < start_ms || ts >= end_ms || !std::isfinite(contracts) || contracts <= 0.0) continue;
        ordered[ts] = {
            {"timestamp_ms", ts}, {"open_interest", contracts},
            {"open_interest_value_usd", nullptr}, {"retrieved_at_utc", retrieved_at},
            {"open_interest_unit", "contracts"},
            {"open_interest_base", contracts * contract.multiplier},
            {"open_interest_base_currency", contract.base},
            {"open_interest_value_currency", "UNAVAILABLE"},
            {"value_usd_status", "UNAVAILABLE_REQUIRES_ALIGNED_MARK_PRICE"}
        };
    }
    json result = json::array();
    for (const auto& [ts, row] : ordered) {
        (void)ts;
        result.push_back(row);
    }
    return result;
}

inline std::string open_interest_request_url(const Contract& contract,
                                                std::int64_t start_ms,
                                                std::int64_t end_ms,
                                                std::size_t page_size = 100U) {
    if (start_ms <= 0 || end_ms <= start_ms || page_size == 0U || page_size > 100U) {
        throw std::invalid_argument("kucoin_open_interest_query_invalid");
    }
    // Live endpoint verification: millisecond bounds return historical rows;
    // second-based bounds returned an empty data array in the 2026-11-27 run.
    return "https://api.kucoin.com/api/ua/v2/market/open-interest?symbol=" +
        contract.symbol + "&interval=1hour&startAt=" + std::to_string(start_ms) +
        "&endAt=" + std::to_string(end_ms) +
        "&pageSize=" + std::to_string(page_size);
}

inline std::string open_interest_daily_request_url(const Contract& contract,
                                                     std::int64_t start_ms,
                                                     std::int64_t end_ms,
                                                     std::size_t page_size = 100U) {
    if (start_ms <= 0 || end_ms <= start_ms || page_size == 0U || page_size > 100U) {
        throw std::invalid_argument("kucoin_daily_open_interest_query_invalid");
    }
    // Official UTA public endpoint: 1day history supports up to 70 days.
    return "https://api.kucoin.com/api/ua/v1/market/open-interest?symbol=" +
        contract.symbol + "&interval=1day&startAt=" + std::to_string(start_ms) +
        "&endAt=" + std::to_string(end_ms) +
        "&pageSize=" + std::to_string(page_size);
}

inline json parse_open_interest_daily_rows(const json& rows, const Contract& contract,
                                           std::int64_t start_ms, std::int64_t end_ms,
                                           const std::string& retrieved_at) {
    if (!rows.is_array()) throw std::runtime_error("kucoin_daily_open_interest_rows_not_array");
    std::map<std::int64_t, json> ordered;
    for (const auto& row : rows) {
        if (!row.is_object()) continue;
        const auto ts = integer_value(row.value("ts", json{}));
        const double contracts = number_value(row.value("openInterest", json{}));
        if (ts < start_ms || ts >= end_ms || !std::isfinite(contracts) || contracts <= 0.0) continue;
        ordered[ts] = {
            {"timestamp_ms", ts}, {"open_interest", contracts},
            {"open_interest_value_usd", nullptr}, {"retrieved_at_utc", retrieved_at},
            {"open_interest_unit", "contracts"},
            {"open_interest_base", contracts * contract.multiplier},
            {"open_interest_base_currency", contract.base},
            {"open_interest_value_currency", "UNAVAILABLE"},
            {"interval", "1d"},
            {"value_usd_status", "UNAVAILABLE_REQUIRES_ALIGNED_MARK_PRICE"}
        };
    }
    json result = json::array();
    for (const auto& [ts, row] : ordered) {
        (void)ts;
        result.push_back(row);
    }
    return result;
}

inline json fetch_open_interest_daily(const Contract& contract,
                                      std::int64_t start_ms,
                                      std::int64_t end_ms) {
    const auto retrieved_at = utc_iso(now_ms());
    const auto rows = request_data(open_interest_daily_request_url(
        contract, start_ms, end_ms, 100U));
    return parse_open_interest_daily_rows(rows, contract, start_ms, end_ms, retrieved_at);
}

inline bool should_fetch_next_open_interest_page(std::size_t response_rows,
                                                    std::int64_t oldest_timestamp_ms,
                                                    std::int64_t start_ms,
                                                    std::size_t page_size = 100U) noexcept {
    return response_rows >= page_size && oldest_timestamp_ms > start_ms;
}

inline json fetch_open_interest(const Contract& contract, std::int64_t start_ms,
                                std::int64_t end_ms) {
    constexpr std::size_t page_size = 100U;
    constexpr std::size_t max_pages = 4U;
    const auto retrieved_at = utc_iso(now_ms());
    std::map<std::int64_t, json> merged;
    std::int64_t cursor_end_ms = end_ms;

    for (std::size_t page = 0; page < max_pages && cursor_end_ms > start_ms; ++page) {
        const auto url = open_interest_request_url(contract, start_ms, cursor_end_ms, page_size);
        const auto rows = request_data(url);
        const auto parsed = parse_open_interest_rows(rows, contract, start_ms,
                                                     cursor_end_ms, retrieved_at);
        if (parsed.empty()) break;

        std::int64_t oldest_timestamp_ms = std::numeric_limits<std::int64_t>::max();
        for (const auto& row : parsed) {
            const auto timestamp_ms = row.at("timestamp_ms").get<std::int64_t>();
            merged[timestamp_ms] = row;
            oldest_timestamp_ms = std::min(oldest_timestamp_ms, timestamp_ms);
        }

        // Use raw API row count: parsing may drop an inclusive endAt boundary row.
        if (!should_fetch_next_open_interest_page(rows.size(), oldest_timestamp_ms,
                                                  start_ms, page_size)) break;
        // KuCoin returns historical OI newest-first; endAt is also its pagination cursor.
        const auto next_cursor_ms = oldest_timestamp_ms - 1000LL;
        if (next_cursor_ms >= cursor_end_ms || next_cursor_ms <= start_ms) break;
        cursor_end_ms = next_cursor_ms;
    }

    json result = json::array();
    for (const auto& [timestamp_ms, row] : merged) {
        (void)timestamp_ms;
        result.push_back(row);
    }
    return result;
}

inline Bundle fetch_bundle(const Contract& contract, std::int64_t candle_start_ms,
                           std::int64_t end_ms, std::int64_t funding_start_ms,
                           std::int64_t oi_start_ms,
                           std::int64_t daily_oi_start_ms = 0) {
    Bundle bundle;
    bundle.contract = contract;
    try {
        bundle.candles = fetch_candles(contract, candle_start_ms, end_ms);
        if (bundle.candles.empty()) bundle.errors.push_back("ohlcv:kucoin_returned_no_closed_candles");
    } catch (const std::exception& e) {
        bundle.errors.push_back(std::string{"ohlcv:"} + e.what());
    }
    try {
        bundle.funding = fetch_funding(contract, funding_start_ms, end_ms);
        if (bundle.funding.empty()) bundle.errors.push_back("funding:kucoin_returned_no_rows");
    } catch (const std::exception& e) {
        bundle.errors.push_back(std::string{"funding:"} + e.what());
    }
    try {
        bundle.open_interest = fetch_open_interest(contract, oi_start_ms, end_ms);
        if (bundle.open_interest.empty()) bundle.errors.push_back("open_interest:kucoin_returned_no_rows");
    } catch (const std::exception& e) {
        bundle.errors.push_back(std::string{"open_interest:"} + e.what());
    }
    try {
        const auto daily_start = daily_oi_start_ms > 0
            ? daily_oi_start_ms : end_ms - 30LL * kDayMs;
        bundle.open_interest_daily = fetch_open_interest_daily(contract, daily_start, end_ms);
        if (bundle.open_interest_daily.empty())
            bundle.errors.push_back("open_interest_daily:kucoin_returned_no_rows");
    } catch (const std::exception& e) {
        bundle.errors.push_back(std::string{"open_interest_daily:"} + e.what());
    }
    return bundle;
}

inline Bundle fetch_bundle(const std::string& canonical_symbol,
                           std::int64_t candle_start_ms, std::int64_t end_ms,
                           std::int64_t funding_start_ms, std::int64_t oi_start_ms,
                           std::int64_t daily_oi_start_ms = 0) {
    const auto contract = find_contract(canonical_symbol);
    if (!contract) throw std::runtime_error("kucoin_usdt_linear_perpetual_not_found base=" + canonical_symbol);
    return fetch_bundle(*contract, candle_start_ms, end_ms, funding_start_ms,
                        oi_start_ms, daily_oi_start_ms);
}

inline json live_probe(const std::string& canonical_symbol = "BTC") {
    const auto end_ms = (now_ms() / kHourMs) * kHourMs;
    const auto bundle = fetch_bundle(canonical_symbol, end_ms - 7LL * kDayMs, end_ms,
                                     end_ms - 30LL * kDayMs, end_ms - 7LL * kDayMs);
    const auto oi_days = bundle.open_interest.size() >= 2U
        ? static_cast<double>(bundle.open_interest.back().at("timestamp_ms").get<std::int64_t>() -
                              bundle.open_interest.front().at("timestamp_ms").get<std::int64_t>()) /
              static_cast<double>(kDayMs)
        : 0.0;
    const auto daily_oi_days = bundle.open_interest_daily.size() >= 2U
        ? static_cast<double>(bundle.open_interest_daily.back().at("timestamp_ms").get<std::int64_t>() -
                              bundle.open_interest_daily.front().at("timestamp_ms").get<std::int64_t>()) /
              static_cast<double>(kDayMs)
        : 0.0;
    const bool pass = !bundle.candles.empty() && !bundle.funding.empty() &&
                      !bundle.open_interest.empty() && !bundle.open_interest_daily.empty();
    return {
        {"status", pass ? "PASS" : "FAIL"},
        {"symbol", bundle.contract.symbol},
        {"ohlcv_rows", bundle.candles.size()},
        {"funding_rows", bundle.funding.size()},
        {"open_interest_hourly_rows", bundle.open_interest.size()},
        {"open_interest_hourly_coverage_days", oi_days},
        {"open_interest_daily_rows", bundle.open_interest_daily.size()},
        {"open_interest_daily_coverage_days", daily_oi_days},
        {"open_interest_daily_notional_status", "UNAVAILABLE"},
        {"equivalence", daily_oi_days >= 29.0 ? "PARTIAL_HOURLY_OI_WINDOW" : "FAIL"},
        {"limitation", "Daily OI provides the 30-day history requirement; hourly OI is a separate shorter-window supplement and must not be represented as 30-day hourly history."},
        {"errors", bundle.errors}
    };
}

} // namespace cfss::kucoin
