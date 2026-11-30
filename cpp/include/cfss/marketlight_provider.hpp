#pragma once

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace cfss::marketlight {
using json = nlohmann::json;

struct DerivativesSnapshot {
    json open_interest = json::array();
    json funding = json::array();
    json coverage = json::object();
};

inline bool numeric_value(const json& value, double& out) {
    try {
        if (value.is_number()) out = value.get<double>();
        else if (value.is_string()) out = std::stod(value.get<std::string>());
        else return false;
        return std::isfinite(out);
    } catch (...) {
        return false;
    }
}

inline bool integer_value(const json& value, std::int64_t& out) {
    try {
        if (value.is_number_integer()) out = value.get<std::int64_t>();
        else if (value.is_number()) out = static_cast<std::int64_t>(value.get<double>());
        else if (value.is_string()) out = std::stoll(value.get<std::string>());
        else return false;
        return out > 0;
    } catch (...) {
        return false;
    }
}

inline double series_coverage_days(const std::vector<std::int64_t>& timestamps) {
    if (timestamps.size() < 2U) return 0.0;
    const auto [minimum, maximum] = std::minmax_element(timestamps.begin(), timestamps.end());
    return static_cast<double>(*maximum - *minimum) / 86400000.0;
}

inline DerivativesSnapshot parse_derivatives(
    const json& payload, const std::string& expected_base,
    std::int64_t retrieved_at_ms, const std::string& retrieved_at_utc) {
    if (!payload.is_object())
        throw std::invalid_argument("marketlight_payload_not_object");
    if (payload.contains("base") && payload.at("base").is_string() &&
        payload.at("base").get<std::string>() != expected_base)
        throw std::invalid_argument("marketlight_base_mismatch");

    DerivativesSnapshot result;
    std::vector<std::int64_t> oi_daily_timestamps;
    std::vector<std::int64_t> oi_hourly_timestamps;
    std::vector<std::int64_t> funding_timestamps;
    std::map<std::string, std::vector<std::int64_t>> funding_timestamps_by_exchange;
    std::map<std::string, double> interval_hours_by_exchange;
    std::set<std::pair<std::int64_t, std::string>> funding_seen;

    const json oi = payload.value("oi", json::object());
    const json funding = payload.value("funding", json::object());
    std::int64_t oi_as_of_ms = 0;
    if (oi.is_object() && oi.contains("asOfMs"))
        (void)integer_value(oi.at("asOfMs"), oi_as_of_ms);

    const auto append_oi = [&](std::int64_t timestamp_ms, double value_usd,
                               const std::string& interval, const std::string& exchange,
                               const std::string& aggregation_scope) {
        if (timestamp_ms <= 0 || value_usd <= 0.0 || !std::isfinite(value_usd)) return;
        result.open_interest.push_back({
            {"timestamp_ms", timestamp_ms},
            {"open_interest", nullptr},
            {"open_interest_unit", "usd_notional"},
            {"open_interest_base", nullptr},
            {"open_interest_base_currency", "USD"},
            {"open_interest_value_usd", value_usd},
            {"open_interest_value_currency", "USD"},
            {"retrieved_at_utc", retrieved_at_utc},
            {"interval", interval},
            {"exchange", exchange},
            {"aggregation_scope", aggregation_scope}
        });
    };

    double total_oi_usd = 0.0;
    if (oi.contains("total") && numeric_value(oi.at("total"), total_oi_usd) &&
        oi_as_of_ms > 0) {
        append_oi(oi_as_of_ms, total_oi_usd, "snapshot",
                  "MARKETLIGHT_AGGREGATE", "AGGREGATED_MULTI_VENUE");
    }

    const auto append_oi_series = [&](const json& series, const std::string& interval,
                                      std::vector<std::int64_t>& timestamps) {
        if (!series.is_array()) return;
        for (const auto& point : series) {
            if (!point.is_array() || point.size() < 2U) continue;
            std::int64_t timestamp_ms = 0;
            double value_usd = 0.0;
            if (!integer_value(point.at(0), timestamp_ms) ||
                !numeric_value(point.at(1), value_usd) || value_usd <= 0.0) continue;
            append_oi(timestamp_ms, value_usd, interval,
                      "MARKETLIGHT_AGGREGATE", "AGGREGATED_MULTI_VENUE");
            timestamps.push_back(timestamp_ms);
        }
    };
    if (oi.is_object()) {
        append_oi_series(oi.value("daily", json::array()), "1d", oi_daily_timestamps);
        append_oi_series(oi.value("hourly", json::array()), "1h", oi_hourly_timestamps);
    }

    if (oi.contains("byExchange") && oi.at("byExchange").is_array() && oi_as_of_ms > 0) {
        for (const auto& row : oi.at("byExchange")) {
            if (!row.is_object()) continue;
            const std::string exchange = row.value("exchange", std::string{});
            double value_usd = 0.0;
            if (exchange.empty() || !row.contains("usd") ||
                !numeric_value(row.at("usd"), value_usd) || value_usd <= 0.0) continue;
            append_oi(oi_as_of_ms, value_usd, "snapshot", exchange, "SINGLE_VENUE");
        }
    }

    if (funding.contains("byExchange") && funding.at("byExchange").is_array()) {
        for (const auto& row : funding.at("byExchange")) {
            if (!row.is_object()) continue;
            const std::string exchange = row.value("exchange", std::string{});
            double interval_hours = 0.0;
            if (!exchange.empty() && row.contains("intervalHours") &&
                numeric_value(row.at("intervalHours"), interval_hours) && interval_hours > 0.0)
                interval_hours_by_exchange[exchange] = interval_hours;
        }
    }

    const auto append_funding = [&](std::int64_t timestamp_ms, double rate,
                                    const std::string& exchange) {
        if (timestamp_ms <= 0 || exchange.empty() || !std::isfinite(rate)) return;
        if (!funding_seen.emplace(timestamp_ms, exchange).second) return;
        json interval_hours = nullptr;
        const auto interval = interval_hours_by_exchange.find(exchange);
        if (interval != interval_hours_by_exchange.end()) interval_hours = interval->second;
        result.funding.push_back({
            {"timestamp_ms", timestamp_ms},
            {"funding_rate", rate},
            {"mark_price", nullptr},
            {"retrieved_at_utc", retrieved_at_utc},
            {"funding_rate_unit", "fraction"},
            {"mark_price_currency", "NOT_AVAILABLE"},
            {"exchange", exchange},
            {"funding_interval_hours", interval_hours},
            {"aggregation_scope", "SINGLE_VENUE"}
        });
        funding_timestamps.push_back(timestamp_ms);
        funding_timestamps_by_exchange[exchange].push_back(timestamp_ms);
    };

    if (funding.contains("history") && funding.at("history").is_object()) {
        for (auto it = funding.at("history").begin(); it != funding.at("history").end(); ++it) {
            const std::string exchange = it.key();
            if (!it.value().is_array()) continue;
            for (const auto& point : it.value()) {
                if (!point.is_array() || point.size() < 2U) continue;
                std::int64_t timestamp_ms = 0;
                double rate = 0.0;
                if (!integer_value(point.at(0), timestamp_ms) ||
                    !numeric_value(point.at(1), rate)) continue;
                append_funding(timestamp_ms, rate, exchange);
            }
        }
    }

    if (funding.contains("byExchange") && funding.at("byExchange").is_array()) {
        for (const auto& row : funding.at("byExchange")) {
            if (!row.is_object()) continue;
            const std::string exchange = row.value("exchange", std::string{});
            std::int64_t rate_ms = 0;
            double rate = 0.0;
            if (!exchange.empty() && row.contains("rateMs") &&
                integer_value(row.at("rateMs"), rate_ms) &&
                row.contains("rate") && numeric_value(row.at("rate"), rate))
                append_funding(rate_ms, rate, exchange);
        }
    }

    std::sort(result.open_interest.begin(), result.open_interest.end(),
        [](const json& a, const json& b) {
            if (a.at("timestamp_ms") != b.at("timestamp_ms"))
                return a.at("timestamp_ms").get<std::int64_t>() < b.at("timestamp_ms").get<std::int64_t>();
            if (a.at("interval") != b.at("interval"))
                return a.at("interval").get<std::string>() < b.at("interval").get<std::string>();
            return a.at("exchange").get<std::string>() < b.at("exchange").get<std::string>();
        });
    std::sort(result.funding.begin(), result.funding.end(),
        [](const json& a, const json& b) {
            if (a.at("timestamp_ms") != b.at("timestamp_ms"))
                return a.at("timestamp_ms").get<std::int64_t>() < b.at("timestamp_ms").get<std::int64_t>();
            return a.at("exchange").get<std::string>() < b.at("exchange").get<std::string>();
        });

    double funding_max_days = 0.0;
    double funding_min_days = std::numeric_limits<double>::max();
    json funding_by_exchange = json::object();
    for (const auto& [exchange, timestamps] : funding_timestamps_by_exchange) {
        const double days = series_coverage_days(timestamps);
        funding_by_exchange[exchange] = {
            {"coverage_days", days},
            {"points", timestamps.size()}
        };
        funding_max_days = std::max(funding_max_days, days);
        funding_min_days = std::min(funding_min_days, days);
    }
    if (funding_timestamps_by_exchange.empty()) funding_min_days = 0.0;

    std::int64_t funding_latest_ms = 0;
    for (const auto timestamp : funding_timestamps)
        funding_latest_ms = std::max(funding_latest_ms, timestamp);
    const std::int64_t oi_latest_ms = oi_as_of_ms;

    result.coverage = {
        {"provider_id", "marketlight"},
        {"data_attribution", "Marketlight public derivatives API — CC BY 4.0"},
        {"oi_daily_points", oi_daily_timestamps.size()},
        {"oi_hourly_points", oi_hourly_timestamps.size()},
        {"oi_daily_coverage_days", series_coverage_days(oi_daily_timestamps)},
        {"oi_hourly_coverage_days", series_coverage_days(oi_hourly_timestamps)},
        {"oi_coverage_days", series_coverage_days(oi_daily_timestamps)},
        {"oi_latest_timestamp_ms", oi_latest_ms},
        {"oi_latest_age_ms", oi_latest_ms > 0 ? std::max<std::int64_t>(0, retrieved_at_ms - oi_latest_ms) : -1},
        {"funding_points", funding_timestamps.size()},
        {"funding_coverage_days_max_exchange", funding_max_days},
        {"funding_coverage_days_min_exchange", funding_min_days},
        {"funding_latest_timestamp_ms", funding_latest_ms},
        {"funding_latest_age_ms", funding_latest_ms > 0 ? std::max<std::int64_t>(0, retrieved_at_ms - funding_latest_ms) : -1},
        {"funding_coverage_by_exchange", funding_by_exchange},
        {"funding_30d_coverage_met", funding_max_days >= 30.0}
    };
    return result;
}

} // namespace cfss::marketlight
