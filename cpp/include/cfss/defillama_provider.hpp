#pragma once

#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <stdexcept>
#include <vector>

namespace cfss::defillama {

using json = nlohmann::json;

struct HttpResponse {
    CURLcode transport{CURLE_FAILED_INIT};
    long status{0};
    std::string body;
};

inline std::size_t write_body(char* data, std::size_t size, std::size_t count, void* context) {
    if (context == nullptr || (size != 0U && count > std::numeric_limits<std::size_t>::max() / size)) return 0U;
    const auto bytes = size * count;
    static_cast<std::string*>(context)->append(data, bytes);
    return bytes;
}

inline HttpResponse get(const std::string& url, long timeout_seconds = 15L) {
    HttpResponse response;
    CURL* handle = curl_easy_init();
    if (handle == nullptr) return response;
    curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, write_body);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, &response.body);
    curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, 8L);
    curl_easy_setopt(handle, CURLOPT_TIMEOUT, timeout_seconds);
    curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(handle, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(handle, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(handle, CURLOPT_USERAGENT, "CFSS-CXX20/1.0");
    response.transport = curl_easy_perform(handle);
    if (response.transport == CURLE_OK) curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &response.status);
    curl_easy_cleanup(handle);
    return response;
}

inline std::optional<double> finite_number(const json& value) {
    if (!value.is_number()) return std::nullopt;
    const double parsed = value.get<double>();
    if (!std::isfinite(parsed)) return std::nullopt;
    return parsed;
}

inline std::optional<std::int64_t> integer_timestamp(const json& value) {
    if (value.is_number_integer()) return value.get<std::int64_t>();
    if (value.is_number()) {
        const double parsed = value.get<double>();
        if (std::isfinite(parsed) && parsed > 0.0 &&
            parsed <= static_cast<double>(std::numeric_limits<std::int64_t>::max())) {
            return static_cast<std::int64_t>(parsed);
        }
    }
    return std::nullopt;
}

// نگاشت شناسه‌های ثابت CoinGecko فقط برای درخواست از اوراکل DefiLlama است؛
// تطبیق نهایی با نماد و شناسهٔ canonical داخل پاسخ نیز کنترل می‌شود.
inline std::optional<std::string> coingecko_id_for_base(const std::string& base) {
    static const std::map<std::string, std::string> ids{
        {"BTC", "bitcoin"}, {"ETH", "ethereum"}, {"SOL", "solana"},
        {"BNB", "binancecoin"}, {"XRP", "ripple"}, {"DOGE", "dogecoin"},
        {"ADA", "cardano"}, {"LINK", "chainlink"}, {"AVAX", "avalanche-2"}
    };
    const auto found = ids.find(base);
    if (found == ids.end()) return std::nullopt;
    return found->second;
}

inline json parse_prices_response(
    const json& payload,
    const json& canonical_assets,
    std::int64_t retrieved_at_ms,
    std::int64_t max_age_ms = 600'000LL) {

    if (!canonical_assets.is_array() || canonical_assets.size() != 9U || retrieved_at_ms <= 0 || max_age_ms <= 0) {
        throw std::invalid_argument("defillama_reference_input_invalid");
    }

    const json coins = payload.is_object() ? payload.value("coins", json::object()) : json::object();
    json rows = json::array();
    std::size_t valid_count = 0U;
    std::size_t fresh_count = 0U;
    std::size_t high_confidence_count = 0U;

    for (const auto& asset : canonical_assets) {
        const auto canonical_id = asset.value("canonical_id", std::string{});
        const auto symbol = asset.value("symbol", std::string{});
        const auto base = asset.value("base_symbol", std::string{});
        const auto coin_id = coingecko_id_for_base(base);
        json row{
            {"canonical_id", canonical_id}, {"symbol", symbol},
            {"provider_id", "defillama_price_oracle"},
            {"provider_asset_id", nullptr}, {"source_timestamp_ms", nullptr},
            {"retrieved_at_ms", retrieved_at_ms}, {"source_age_ms", nullptr},
            {"price_usd", nullptr}, {"confidence", nullptr},
            {"freshness_status", "UNAVAILABLE"}, {"data_quality", "UNAVAILABLE"},
            {"mapping_status", coin_id ? "NOT_TESTED" : "NOT_MAPPED"}
        };

        if (!coin_id || !coins.is_object()) {
            rows.push_back(std::move(row));
            continue;
        }

        const auto provider_key = "coingecko:" + *coin_id;
        row["provider_asset_id"] = provider_key;
        row["mapping_status"] = "MATCHED";
        const auto found = coins.find(provider_key);
        if (found == coins.end() || !found->is_object()) {
            row["mapping_status"] = "NOT_FOUND";
            rows.push_back(std::move(row));
            continue;
        }

        const auto provider_symbol = found->value("symbol", std::string{});
        const auto price = finite_number(found->value("price", json{}));
        const auto confidence = finite_number(found->value("confidence", json{}));
        const auto timestamp_seconds = integer_timestamp(found->value("timestamp", json{}));
        if (provider_symbol.empty() || provider_symbol != base) {
            row["mapping_status"] = "SYMBOL_MISMATCH";
            rows.push_back(std::move(row));
            continue;
        }
        if (price && *price > 0.0) {
            row["price_usd"] = *price;
            ++valid_count;
        }
        if (confidence && *confidence >= 0.0 && *confidence <= 1.0) {
            row["confidence"] = *confidence;
            if (*confidence >= 0.90) ++high_confidence_count;
        }
        if (timestamp_seconds && *timestamp_seconds > 0 &&
            *timestamp_seconds <= std::numeric_limits<std::int64_t>::max() / 1000LL) {
            const auto source_ms = *timestamp_seconds * 1000LL;
            const auto age = retrieved_at_ms - source_ms;
            row["source_timestamp_ms"] = source_ms;
            row["source_age_ms"] = age;
            row["freshness_status"] = age < 0 ? "FUTURE_TIMESTAMP" : (age <= max_age_ms ? "LIVE" : "STALE");
            if (age >= 0 && age <= max_age_ms) ++fresh_count;
        } else {
            row["freshness_status"] = "INVALID_TIMESTAMP";
        }

        if (price && *price > 0.0 && confidence && *confidence >= 0.90 &&
            row["freshness_status"] == "LIVE") {
            row["data_quality"] = "REAL";
        } else if (price && *price > 0.0) {
            row["data_quality"] = "PROXY";
        }
        rows.push_back(std::move(row));
    }

    const bool live = rows.size() == 9U && valid_count == 9U &&
        fresh_count == 9U && high_confidence_count == 9U;
    return {
        {"provider", {
            {"provider_id", "defillama_price_oracle"},
            {"source_class", "NON_EXCHANGE_MARKET_WIDE_PRICE_ORACLE"},
            {"endpoint", "https://coins.llama.fi/prices/current/{coins}"},
            {"access_tier", "FREE_PUBLIC_NO_KEY"},
            {"authentication_required", false},
            {"terms_eligibility", "NOT_VERIFIED"},
            {"iran_eligibility", "NOT_VERIFIED"},
            {"data_use_status", "PERSONAL_NONCOMMERCIAL_ONLY_PENDING_REVIEW"},
            {"redistribution_status", "RESTRICTED"},
            {"underlying_constituent_overlap_status", "NOT_VERIFIED"},
            {"retrieved_at_ms", retrieved_at_ms},
            {"http_status", nullptr},
            {"transport_status", "NOT_TESTED"},
            {"asset_count", rows.size()},
            {"valid_asset_count", valid_count},
            {"fresh_asset_count", fresh_count},
            {"high_confidence_asset_count", high_confidence_count},
            {"status", live ? "LIVE" : "DEGRADED"}
        }},
        {"assets", rows}
    };
}

inline json unavailable_bundle(const json& canonical_assets, std::int64_t retrieved_at_ms,
                              const std::string& reason) {
    auto result = parse_prices_response(json::object(), canonical_assets, retrieved_at_ms);
    result["provider"]["status"] = "UNAVAILABLE";
    result["provider"]["error_code"] = reason;
    return result;
}

inline json fetch_prices(const json& canonical_assets, std::int64_t retrieved_at_ms,
                         std::int64_t max_age_ms = 600'000LL) {
    std::string ids;
    for (const auto& asset : canonical_assets) {
        const auto base = asset.value("base_symbol", std::string{});
        const auto id = coingecko_id_for_base(base);
        if (!ids.empty()) ids += ",";
        if (id) ids += "coingecko:" + *id;
    }
    if (ids.empty()) {
        return parse_prices_response(json::object(), canonical_assets, retrieved_at_ms, max_age_ms);
    }

    const std::string url = "https://coins.llama.fi/prices/current/" + ids;
    const auto response = get(url);
    json result;
    if (response.transport == CURLE_OK && response.status == 200L) {
        try {
            result = parse_prices_response(json::parse(response.body), canonical_assets, retrieved_at_ms, max_age_ms);
        } catch (const std::exception&) {
            result = parse_prices_response(json::object(), canonical_assets, retrieved_at_ms, max_age_ms);
        }
    } else {
        result = parse_prices_response(json::object(), canonical_assets, retrieved_at_ms, max_age_ms);
    }
    result["provider"]["http_status"] = response.transport == CURLE_OK ? json(response.status) : json(nullptr);
    result["provider"]["transport_status"] = response.transport == CURLE_OK ? "OK" : curl_easy_strerror(response.transport);
    if (response.transport != CURLE_OK || response.status != 200L) {
        result["provider"]["status"] = "UNAVAILABLE";
        result["provider"]["error_code"] = "DEFILLAMA_HTTP_OR_TRANSPORT_FAILURE";
    }
    return result;
}

} // namespace cfss::defillama
