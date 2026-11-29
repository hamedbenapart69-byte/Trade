#pragma once

#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace cfss::aggregator {
using json = nlohmann::json;

struct OptimistFiAsset {
    std::string base;
    std::string as_of;
    double price{0.0};
    double volume_24h_usd{0.0};
    double open_interest_usd{0.0};
    double funding_rate_hourly{0.0};
    int venue_count{0};
    std::vector<std::string> venues;
};

struct MarketlightCoverage {
    std::string base;
    std::int64_t updated_ms{0};
    int oi_daily_points{0};
    double oi_daily_days{0.0};
    int oi_hourly_points{0};
    double oi_hourly_days{0.0};
    int funding_history_points{0};
    double funding_history_days{0.0};
    std::vector<std::string> venues;
};

inline double required_number(const json& value, const char* key) {
    if (!value.is_object() || !value.contains(key) || value.at(key).is_null() ||
        !value.at(key).is_number()) {
        throw std::runtime_error(std::string("missing_numeric_field:") + key);
    }
    const double number = value.at(key).get<double>();
    if (!std::isfinite(number)) throw std::runtime_error(std::string("non_finite_field:") + key);
    return number;
}

inline std::string required_string(const json& value, const char* key) {
    if (!value.is_object() || !value.contains(key) || !value.at(key).is_string()) {
        throw std::runtime_error(std::string("missing_string_field:") + key);
    }
    return value.at(key).get<std::string>();
}

inline std::pair<int, double> series_coverage_days(const json& series) {
    if (!series.is_array() || series.empty()) return {0, 0.0};
    std::int64_t first = 0;
    std::int64_t last = 0;
    int count = 0;
    for (const auto& point : series) {
        if (!point.is_array() || point.size() < 2 || !point[0].is_number()) continue;
        const auto timestamp = point[0].get<std::int64_t>();
        if (timestamp <= 0) continue;
        if (count == 0 || timestamp < first) first = timestamp;
        if (count == 0 || timestamp > last) last = timestamp;
        ++count;
    }
    const double days = count > 1 && last >= first
        ? static_cast<double>(last - first) / 86400000.0 : 0.0;
    return {count, days};
}

inline OptimistFiAsset parse_optimistfi_asset(const json& response, const std::string& expected_base) {
    if (!response.is_object() || !response.contains("asset") || !response.at("asset").is_object()) {
        throw std::runtime_error("optimistfi_asset_payload_missing");
    }
    const auto& asset = response.at("asset");
    OptimistFiAsset out;
    out.base = required_string(asset, "base");
    if (out.base != expected_base) throw std::runtime_error("optimistfi_base_mismatch");
    if (required_string(asset, "assetClass") != "crypto") {
        throw std::runtime_error("optimistfi_non_crypto_asset_rejected");
    }
    out.as_of = required_string(response, "asOf");
    out.price = required_number(asset, "price");
    out.volume_24h_usd = required_number(asset, "volume24hUsd");
    out.open_interest_usd = required_number(asset, "openInterestUsd");
    out.funding_rate_hourly = required_number(asset, "fundingRateHourly");
    out.venue_count = asset.value("venueCount", 0);
    if (out.price <= 0.0 || out.volume_24h_usd <= 0.0 || out.open_interest_usd <= 0.0 ||
        out.venue_count < 2) {
        throw std::runtime_error("optimistfi_asset_quality_gate_failed");
    }
    if (asset.contains("venues") && asset.at("venues").is_array()) {
        for (const auto& venue : asset.at("venues")) {
            if (venue.is_object() && venue.contains("venue") && venue.at("venue").is_string()) {
                out.venues.push_back(venue.at("venue").get<std::string>());
            }
        }
    }
    std::sort(out.venues.begin(), out.venues.end());
    out.venues.erase(std::unique(out.venues.begin(), out.venues.end()), out.venues.end());
    return out;
}

inline MarketlightCoverage parse_marketlight_derivatives(const json& response, const std::string& expected_base) {
    if (!response.is_object()) throw std::runtime_error("marketlight_payload_not_object");
    MarketlightCoverage out;
    out.base = required_string(response, "base");
    if (out.base != expected_base) throw std::runtime_error("marketlight_base_mismatch");
    out.updated_ms = response.value("updatedMs", static_cast<std::int64_t>(0));
    if (!response.contains("oi") || !response.at("oi").is_object()) {
        throw std::runtime_error("marketlight_oi_missing");
    }
    const auto& oi = response.at("oi");
    const auto daily = oi.contains("daily") ? series_coverage_days(oi.at("daily")) : std::pair<int,double>{0,0.0};
    const auto hourly = oi.contains("hourly") ? series_coverage_days(oi.at("hourly")) : std::pair<int,double>{0,0.0};
    out.oi_daily_points = daily.first;
    out.oi_daily_days = daily.second;
    out.oi_hourly_points = hourly.first;
    out.oi_hourly_days = hourly.second;

    if (oi.contains("byExchange") && oi.at("byExchange").is_array()) {
        for (const auto& row : oi.at("byExchange")) {
            if (row.is_object() && row.contains("exchange") && row.at("exchange").is_string()) {
                out.venues.push_back(row.at("exchange").get<std::string>());
            }
        }
    }
    std::sort(out.venues.begin(), out.venues.end());
    out.venues.erase(std::unique(out.venues.begin(), out.venues.end()), out.venues.end());

    if (!response.contains("funding") || !response.at("funding").is_object()) {
        throw std::runtime_error("marketlight_funding_missing");
    }
    const auto& funding = response.at("funding");
    if (funding.contains("history") && funding.at("history").is_object()) {
        for (auto it = funding.at("history").begin(); it != funding.at("history").end(); ++it) {
            const auto coverage = series_coverage_days(it.value());
            if (coverage.first > out.funding_history_points) out.funding_history_points = coverage.first;
            if (coverage.second > out.funding_history_days) out.funding_history_days = coverage.second;
        }
    }
    return out;
}

inline std::string normalize_venue(std::string venue) {
    std::transform(venue.begin(), venue.end(), venue.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    for (const std::string suffix : {"-futures", "-perp", "-swap", "-perpetual"}) {
        if (venue.size() >= suffix.size() &&
            venue.compare(venue.size() - suffix.size(), suffix.size(), suffix) == 0) {
            venue.resize(venue.size() - suffix.size());
            break;
        }
    }
    return venue;
}

inline int venue_overlap_count(const OptimistFiAsset& optimistfi, const MarketlightCoverage& marketlight) {
    std::set<std::string> left;
    for (const auto& venue : optimistfi.venues) left.insert(normalize_venue(venue));
    int overlap = 0;
    for (const auto& venue : marketlight.venues) {
        if (left.contains(normalize_venue(venue))) ++overlap;
    }
    return overlap;
}

} // namespace cfss::aggregator
