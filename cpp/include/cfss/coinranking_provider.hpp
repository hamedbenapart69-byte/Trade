#pragma once

#include "cfss/provider_resilience.hpp"

#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace cfss::coinranking {

using json = nlohmann::json;

struct AssetMapping {
    std::string canonical_id;
    std::string symbol;
    std::string name;
    std::int64_t coinmarketcap_id;
};

inline const std::vector<AssetMapping>& canonical_mappings() {
    static const std::vector<AssetMapping> mappings{
        {"cfss:asset:BTC", "BTC", "Bitcoin", 1},
        {"cfss:asset:ETH", "ETH", "Ethereum", 1027},
        {"cfss:asset:SOL", "SOL", "Solana", 5426},
        {"cfss:asset:BNB", "BNB", "BNB", 1839},
        {"cfss:asset:XRP", "XRP", "XRP", 52},
        {"cfss:asset:DOGE", "DOGE", "Dogecoin", 74},
        {"cfss:asset:ADA", "ADA", "Cardano", 2010},
        {"cfss:asset:LINK", "LINK", "Chainlink", 1975},
        {"cfss:asset:AVAX", "AVAX", "Avalanche", 5805}
    };
    return mappings;
}

inline const AssetMapping* mapping_for(const json& asset) {
    const auto id = asset.value("canonical_id", std::string{});
    const auto found = std::find_if(canonical_mappings().begin(), canonical_mappings().end(),
        [&](const AssetMapping& item) { return item.canonical_id == id; });
    if (found == canonical_mappings().end()) return nullptr;
    if (asset.value("base_symbol", std::string{}) != found->symbol) return nullptr;
    if (asset.value("canonical_name", found->name) != found->name) return nullptr;
    return &*found;
}

inline std::optional<double> finite_number(const json& value) {
    try {
        double parsed = 0.0;
        if (value.is_number()) parsed = value.get<double>();
        else if (value.is_string()) {
            const auto raw = value.get<std::string>();
            std::size_t consumed = 0U;
            parsed = std::stod(raw, &consumed);
            if (consumed != raw.size()) return std::nullopt;
        } else return std::nullopt;
        if (!std::isfinite(parsed)) return std::nullopt;
        return parsed;
    } catch (...) {
        return std::nullopt;
    }
}

inline std::optional<std::int64_t> integer_value(const json& value) {
    try {
        if (value.is_number_integer()) return value.get<std::int64_t>();
        if (value.is_number()) {
            const auto parsed = value.get<double>();
            if (std::isfinite(parsed) && parsed > 0.0 &&
                std::floor(parsed) == parsed &&
                parsed <= static_cast<double>(std::numeric_limits<std::int64_t>::max())) {
                return static_cast<std::int64_t>(parsed);
            }
        }
        if (value.is_string()) {
            const auto raw = value.get<std::string>();
            std::size_t consumed = 0U;
            const auto parsed = std::stoll(raw, &consumed);
            if (consumed == raw.size()) return parsed;
        }
    } catch (...) {}
    return std::nullopt;
}

inline std::string integer_string(const json& value) {
    if (value.is_string()) return value.get<std::string>();
    if (value.is_number_integer()) return std::to_string(value.get<std::int64_t>());
    if (value.is_number()) {
        const auto parsed = value.get<double>();
        if (std::isfinite(parsed) && std::floor(parsed) == parsed)
            return std::to_string(static_cast<std::int64_t>(parsed));
    }
    return {};
}

inline std::size_t write_body(char* data, std::size_t size, std::size_t count, void* context) {
    if (context == nullptr || (size != 0U && count > std::numeric_limits<std::size_t>::max() / size)) return 0U;
    const auto bytes = size * count;
    static_cast<std::string*>(context)->append(data, bytes);
    return bytes;
}

inline std::size_t write_header(char* data, std::size_t size, std::size_t count, void* context) {
    if (context == nullptr || (size != 0U && count > std::numeric_limits<std::size_t>::max() / size)) return 0U;
    const auto bytes = size * count;
    std::string line(data, bytes);
    std::transform(line.begin(), line.end(), line.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    const std::string prefix = "retry-after:";
    if (line.rfind(prefix, 0U) == 0U) {
        try {
            const auto value = std::stol(line.substr(prefix.size()));
            if (value > 0L) *static_cast<long*>(context) = std::min(value, 3L);
        } catch (...) {}
    }
    return bytes;
}

struct HttpResponse {
    CURLcode transport{CURLE_FAILED_INIT};
    long status{0};
    long retry_after_seconds{0};
    std::string body;
};

inline HttpResponse get_once(const std::string& url, const std::string& api_key) {
    HttpResponse response;
    CURL* handle = curl_easy_init();
    if (handle == nullptr) return response;

    curl_slist* headers = nullptr;
    const std::string auth_header = "x-access-token: " + api_key;
    headers = curl_slist_append(headers, auth_header.c_str());
    headers = curl_slist_append(headers, "Accept: application/json");

    curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
    curl_easy_setopt(handle, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, write_body);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, &response.body);
    curl_easy_setopt(handle, CURLOPT_HEADERFUNCTION, write_header);
    curl_easy_setopt(handle, CURLOPT_HEADERDATA, &response.retry_after_seconds);
    curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT_MS, 3000L);
    curl_easy_setopt(handle, CURLOPT_TIMEOUT_MS, 8000L);
    curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(handle, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(handle, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(handle, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(handle, CURLOPT_USERAGENT, "CFSS-CXX20/1.0");

    response.transport = curl_easy_perform(handle);
    if (response.transport == CURLE_OK) curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &response.status);

    curl_slist_free_all(headers);
    curl_easy_cleanup(handle);
    return response;
}

inline cfss::resilience::CircuitBreaker& circuit_breaker() {
    static cfss::resilience::CircuitBreaker breaker{3U, std::chrono::seconds(60)};
    return breaker;
}

inline bool retryable(const HttpResponse& response) {
    return response.transport != CURLE_OK || response.status == 408L || response.status == 429L ||
        (response.status >= 500L && response.status <= 599L);
}

inline HttpResponse get_with_one_retry(const std::string& url, const std::string& api_key,
                                       std::size_t& retry_count) {
    HttpResponse response;
    auto& breaker = circuit_breaker();
    if (!breaker.allow_request()) {
        response.transport = CURLE_ABORTED_BY_CALLBACK;
        return response;
    }

    for (int attempt = 0; attempt < 2; ++attempt) {
        response = get_once(url, api_key);
        if (response.transport == CURLE_OK && response.status == 200L) {
            breaker.record_success();
            return response;
        }
        breaker.record_failure();
        if (attempt == 0 && retryable(response)) {
            ++retry_count;
            const auto delay = response.retry_after_seconds > 0L
                ? std::chrono::milliseconds(std::min(response.retry_after_seconds, 3L) * 1000L)
                : std::chrono::milliseconds(750);
            std::this_thread::sleep_for(delay);
            if (!breaker.allow_request()) return response;
            continue;
        }
        break;
    }
    return response;
}

inline std::string coin_list_url(const json& canonical_assets) {
    std::string url = "https://api.coinranking.com/v2/coins?limit=100";
    for (const auto& asset : canonical_assets) {
        const auto symbol = asset.value("base_symbol", std::string{});
        if (symbol.empty()) continue;
        url += "&symbols%5B%5D=" + symbol;
    }
    return url;
}

inline json parse_coin_list_response(const json& payload, const json& canonical_assets,
                                     std::int64_t retrieved_at_ms) {
    if (!canonical_assets.is_array() || canonical_assets.size() != 9U || retrieved_at_ms <= 0) {
        throw std::invalid_argument("coinranking_mapping_input_invalid");
    }
    const bool list_payload_valid = payload.is_object() &&
        payload.value("status", std::string{}) == "success" &&
        payload.contains("data") && payload.at("data").is_object() &&
        payload.at("data").contains("coins") && payload.at("data").at("coins").is_array();
    const auto coins = list_payload_valid ? payload.at("data").at("coins") : json::array();
    json rows = json::array();

    for (const auto& asset : canonical_assets) {
        const auto* expected = mapping_for(asset);
        const auto canonical_id = asset.value("canonical_id", std::string{});
        const auto symbol = asset.value("symbol", std::string{});
        json row{
            {"canonical_id", canonical_id},
            {"symbol", symbol},
            {"provider_id", "coinranking_market_aggregator"},
            {"coinmarketcap_id", expected ? json(expected->coinmarketcap_id) : json(nullptr)},
            {"provider_asset_id", nullptr},
            {"mapping_status", expected ? (list_payload_valid ? "NOT_FOUND" : "NOT_TESTED") : "CANONICAL_MAPPING_INVALID"}
        };
        if (expected == nullptr || !coins.is_array()) {
            rows.push_back(std::move(row));
            continue;
        }

        std::size_t exact_matches = 0U;
        std::string matched_uuid;
        bool id_symbol_mismatch = false;
        bool id_name_mismatch = false;
        for (const auto& coin : coins) {
            if (!coin.is_object()) continue;
            const auto cmc_id = integer_string(coin.value("coinMarketCapId", json{}));
            if (cmc_id != std::to_string(expected->coinmarketcap_id)) continue;
            const auto provider_symbol = coin.value("symbol", std::string{});
            const auto provider_name = coin.value("name", std::string{});
            const auto uuid = coin.value("uuid", std::string{});
            if (provider_symbol != expected->symbol) {
                id_symbol_mismatch = true;
                continue;
            }
            if (provider_name != expected->name) {
                id_name_mismatch = true;
                continue;
            }
            if (uuid.empty()) continue;
            ++exact_matches;
            matched_uuid = uuid;
        }
        if (exact_matches == 1U) {
            row["provider_asset_id"] = matched_uuid;
            row["mapping_status"] = "MATCHED";
        } else if (exact_matches > 1U) {
            row["mapping_status"] = "AMBIGUOUS";
        } else if (id_symbol_mismatch) {
            row["mapping_status"] = "CMC_ID_SYMBOL_MISMATCH";
        } else if (id_name_mismatch) {
            row["mapping_status"] = "CMC_ID_NAME_MISMATCH";
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

inline json unavailable_asset(const json& asset, std::int64_t retrieved_at_ms,
                              const std::string& mapping_status,
                              const std::string& error_code,
                              long http_status = 0L,
                              const std::string& provider_asset_id = {}) {
    const auto* expected = mapping_for(asset);
    return {
        {"canonical_id", asset.value("canonical_id", std::string{})},
        {"symbol", asset.value("symbol", std::string{})},
        {"provider_id", "coinranking_market_aggregator"},
        {"coinmarketcap_id", expected ? json(expected->coinmarketcap_id) : json(nullptr)},
        {"provider_asset_id", provider_asset_id.empty() ? json(nullptr) : json(provider_asset_id)},
        {"source_timestamp_ms", nullptr},
        {"retrieved_at_ms", retrieved_at_ms},
        {"source_age_ms", nullptr},
        {"price_usd", nullptr},
        {"market_count", nullptr},
        {"exchange_count", nullptr},
        {"low_volume", nullptr},
        {"confidence_status", "NOT_PROVIDED"},
        {"freshness_status", "UNAVAILABLE"},
        {"data_quality", "UNAVAILABLE"},
        {"mapping_status", mapping_status},
        {"http_status", http_status > 0L ? json(http_status) : json(nullptr)},
        {"error_code", error_code}
    };
}

inline json parse_coin_detail_response(const json& payload, const json& asset,
                                       const json& mapping_row, std::int64_t retrieved_at_ms,
                                       std::int64_t max_age_ms = 600'000LL,
                                       long http_status = 200L) {
    const auto* expected = mapping_for(asset);
    if (expected == nullptr) {
        return unavailable_asset(asset, retrieved_at_ms, "CANONICAL_MAPPING_INVALID",
                                 "CANONICAL_MAPPING_INVALID", http_status);
    }
    const auto uuid = mapping_row.value("provider_asset_id", std::string{});
    const auto mapping_status = mapping_row.value("mapping_status", std::string{});
    if (mapping_status != "MATCHED" || uuid.empty()) {
        return unavailable_asset(asset, retrieved_at_ms, mapping_status, "COINRANKING_MAPPING_NOT_MATCHED", http_status);
    }

    if (http_status != 200L) {
        return unavailable_asset(asset, retrieved_at_ms, "MATCHED", "COINRANKING_DETAIL_HTTP_ERROR",
                                 http_status, uuid);
    }
    const auto coin = payload.is_object() && payload.value("status", std::string{}) == "success" &&
        payload.contains("data") && payload.at("data").is_object()
        ? payload.at("data").value("coin", json::object()) : json::object();
    if (!coin.is_object() || coin.empty()) {
        return unavailable_asset(asset, retrieved_at_ms, "MATCHED", "COINRANKING_DETAIL_MISSING",
                                 http_status, uuid);
    }

    const auto provider_uuid = coin.value("uuid", std::string{});
    const auto provider_symbol = coin.value("symbol", std::string{});
    const auto provider_name = coin.value("name", std::string{});
    const auto provider_cmc_id = integer_string(coin.value("coinMarketCapId", json{}));
    if (provider_uuid != uuid || provider_symbol != expected->symbol ||
        provider_name != expected->name ||
        provider_cmc_id != std::to_string(expected->coinmarketcap_id)) {
        return unavailable_asset(asset, retrieved_at_ms, "DETAIL_IDENTITY_MISMATCH",
                                 "COINRANKING_DETAIL_IDENTITY_MISMATCH", http_status, uuid);
    }

    const auto price = finite_number(coin.value("price", json{}));
    const auto price_at = integer_value(coin.value("priceAt", json{}));
    const auto market_count = integer_value(coin.value("numberOfMarkets", json{}));
    const auto exchange_count = integer_value(coin.value("numberOfExchanges", json{}));
    const bool low_volume_present = coin.contains("lowVolume") && coin.at("lowVolume").is_boolean();
    const bool low_volume = low_volume_present && coin.at("lowVolume").get<bool>();

    json row = unavailable_asset(asset, retrieved_at_ms, "MATCHED", "COINRANKING_DATA_UNAVAILABLE", http_status);
    row["provider_asset_id"] = uuid;
    row["market_count"] = market_count ? json(*market_count) : json(nullptr);
    row["exchange_count"] = exchange_count ? json(*exchange_count) : json(nullptr);
    row["low_volume"] = low_volume_present ? json(low_volume) : json(nullptr);

    if (price_at && *price_at > 0 &&
        *price_at <= std::numeric_limits<std::int64_t>::max() / 1000LL) {
        const auto source_ms = *price_at * 1000LL;
        const auto age = retrieved_at_ms - source_ms;
        row["source_timestamp_ms"] = source_ms;
        row["source_age_ms"] = age;
        row["freshness_status"] = age < 0 ? "FUTURE_TIMESTAMP" : (age <= max_age_ms ? "LIVE" : "STALE");
    } else {
        row["freshness_status"] = "INVALID_TIMESTAMP";
    }

    const bool market_coverage_ok = market_count && *market_count > 0 &&
        exchange_count && *exchange_count > 0 && low_volume_present;
    if (price && *price > 0.0 && market_coverage_ok) {
        row["price_usd"] = *price;
        if (row["freshness_status"] == "LIVE" && !low_volume) {
            row["data_quality"] = "REAL";
            row["error_code"] = nullptr;
        } else if (row["freshness_status"] == "STALE" || low_volume) {
            row["data_quality"] = "PROXY";
            row["error_code"] = row["freshness_status"] == "STALE"
                ? "COINRANKING_PRICE_STALE" : "COINRANKING_LOW_VOLUME_FLAG";
        } else {
            row["data_quality"] = "UNAVAILABLE";
            row["price_usd"] = nullptr;
            row["error_code"] = "COINRANKING_TIMESTAMP_INVALID";
        }
    } else {
        row["error_code"] = !low_volume_present ? "COINRANKING_LOW_VOLUME_FIELD_MISSING" :
            (market_coverage_ok ? "COINRANKING_PRICE_INVALID" : "COINRANKING_MARKET_COVERAGE_MISSING");
    }
    return row;
}

inline json parse_response_payloads(const json& coin_list_payload,
                                    const std::map<std::string, json>& detail_payloads,
                                    const json& canonical_assets,
                                    std::int64_t retrieved_at_ms,
                                    long list_http_status = 200L,
                                    const std::map<std::string, long>& detail_http_statuses = {},
                                    std::size_t retry_count = 0U,
                                    std::int64_t max_age_ms = 600'000LL) {
    const auto mapping_rows = parse_coin_list_response(coin_list_payload, canonical_assets, retrieved_at_ms);
    std::map<std::string, json> mapping_by_id;
    for (const auto& row : mapping_rows) mapping_by_id[row.value("canonical_id", std::string{})] = row;

    json rows = json::array();
    std::size_t real_count = 0U;
    std::size_t proxy_count = 0U;
    std::size_t unavailable_count = 0U;
    std::size_t valid_mapping_count = 0U;
    std::size_t detail_success_count = 0U;
    for (const auto& asset : canonical_assets) {
        const auto id = asset.value("canonical_id", std::string{});
        const auto mapping_it = mapping_by_id.find(id);
        if (mapping_it == mapping_by_id.end() || mapping_it->second.value("mapping_status", std::string{}) != "MATCHED") {
            const auto status = mapping_it == mapping_by_id.end() ? "NOT_FOUND" :
                mapping_it->second.value("mapping_status", std::string{});
            rows.push_back(unavailable_asset(asset, retrieved_at_ms, status,
                                             "COINRANKING_MAPPING_NOT_MATCHED", list_http_status));
            ++unavailable_count;
            continue;
        }
        ++valid_mapping_count;
        const auto detail_it = detail_payloads.find(id);
        const auto status_it = detail_http_statuses.find(id);
        const long detail_status = status_it == detail_http_statuses.end() ? 0L : status_it->second;
        if (detail_status == 200L) ++detail_success_count;
        const auto detail = detail_it == detail_payloads.end() ? json::object() : detail_it->second;
        auto row = parse_coin_detail_response(detail, asset, mapping_it->second,
                                              retrieved_at_ms, max_age_ms, detail_status);
        const auto quality = row.value("data_quality", std::string{"UNAVAILABLE"});
        if (quality == "REAL") ++real_count;
        else if (quality == "PROXY") ++proxy_count;
        else ++unavailable_count;
        rows.push_back(std::move(row));
    }

    const auto covered_count = real_count + proxy_count;
    const std::string provider_status = real_count == 9U ? "LIVE" :
        (covered_count > 0U ? "DEGRADED" : "UNAVAILABLE");
    const std::string transport_status = list_http_status != 200L ? "FAILED" :
        (detail_success_count == valid_mapping_count && valid_mapping_count == 9U ? "OK" : "PARTIAL");
    return {
        {"provider", {
            {"provider_id", "coinranking_market_aggregator"},
            {"source_class", "NON_EXCHANGE_MARKET_WIDE_AGGREGATOR"},
            {"endpoint", "https://api.coinranking.com/v2/coins and /v2/coin/{uuid}"},
            {"access_tier", "FREE_5000_CALLS_PER_MONTH"},
            {"authentication_required", true},
            {"terms_eligibility", "NOT_VERIFIED"},
            {"iran_eligibility", "NOT_VERIFIED"},
            {"registration_approval_status", "NOT_VERIFIED"},
            {"data_use_status", "INTERNAL_USE_ONLY_PUBLIC_SHARING_ALLOWED_WITH_ATTRIBUTION"},
            {"redistribution_status", "NO_RESALE_WITHOUT_WRITTEN_CONSENT"},
            {"underlying_constituent_overlap_status", "NOT_VERIFIED"},
            {"retrieved_at_ms", retrieved_at_ms},
            {"http_status", list_http_status > 0L ? json(list_http_status) : json(nullptr)},
            {"transport_status", transport_status},
            {"asset_count", rows.size()},
            {"mapped_asset_count", valid_mapping_count},
            {"real_asset_count", real_count},
            {"proxy_asset_count", proxy_count},
            {"unavailable_asset_count", unavailable_count},
            {"calls_per_run", 10},
            {"max_calls_per_run_with_one_retry", 20},
            {"monthly_call_limit", 5000},
            {"rate_limit_per_second", 5},
            {"retry_count", retry_count},
            {"status", provider_status}
        }},
        {"assets", rows}
    };
}

inline json unavailable_bundle(const json& canonical_assets, std::int64_t retrieved_at_ms,
                               const std::string& reason) {
    auto result = parse_response_payloads(json{{"status", "success"}, {"data", {{"coins", json::array()}}}},
                                          {}, canonical_assets, retrieved_at_ms, 0L);
    result["provider"]["status"] = "UNAVAILABLE";
    result["provider"]["transport_status"] = "NOT_TESTED";
    result["provider"]["error_code"] = reason;
    for (auto& row : result["assets"]) {
        row["mapping_status"] = "NOT_TESTED";
        row["error_code"] = reason;
    }
    return result;
}

inline json fetch_prices(const json& canonical_assets, std::int64_t retrieved_at_ms,
                         std::int64_t max_age_ms = 600'000LL) {
    const char* raw_key = std::getenv("COINRANKING_API_KEY");
    const std::string api_key = raw_key == nullptr ? std::string{} : std::string(raw_key);
    if (api_key.empty()) return unavailable_bundle(canonical_assets, retrieved_at_ms, "MISSING_API_KEY");

    std::size_t retry_count = 0U;
    const auto list_response = get_with_one_retry(coin_list_url(canonical_assets), api_key, retry_count);
    if (list_response.transport != CURLE_OK || list_response.status != 200L) {
        auto result = unavailable_bundle(canonical_assets, retrieved_at_ms, "COINRANKING_COIN_LIST_REQUEST_FAILED");
        result["provider"]["http_status"] = list_response.transport == CURLE_OK
            ? json(list_response.status) : json(nullptr);
        result["provider"]["transport_status"] = list_response.transport == CURLE_OK
            ? "HTTP_ERROR" : curl_easy_strerror(list_response.transport);
        result["provider"]["retry_count"] = retry_count;
        return result;
    }

    json list_payload;
    try {
        list_payload = json::parse(list_response.body);
    } catch (...) {
        auto result = unavailable_bundle(canonical_assets, retrieved_at_ms, "COINRANKING_COIN_LIST_JSON_INVALID");
        result["provider"]["http_status"] = list_response.status;
        result["provider"]["transport_status"] = "JSON_INVALID";
        result["provider"]["retry_count"] = retry_count;
        return result;
    }

    const auto mapping_rows = parse_coin_list_response(list_payload, canonical_assets, retrieved_at_ms);
    std::map<std::string, json> mapping_by_id;
    for (const auto& row : mapping_rows) mapping_by_id[row.value("canonical_id", std::string{})] = row;

    std::map<std::string, json> detail_payloads;
    std::map<std::string, long> detail_statuses;
    for (const auto& asset : canonical_assets) {
        const auto id = asset.value("canonical_id", std::string{});
        const auto mapping_it = mapping_by_id.find(id);
        if (mapping_it == mapping_by_id.end() ||
            mapping_it->second.value("mapping_status", std::string{}) != "MATCHED") continue;
        const auto uuid = mapping_it->second.value("provider_asset_id", std::string{});
        const auto url = "https://api.coinranking.com/v2/coin/" + uuid +
            "?referenceCurrencyUuid=yhjMzLPhuIDl";
        const auto response = get_with_one_retry(url, api_key, retry_count);
        detail_statuses[id] = response.transport == CURLE_OK ? response.status : 0L;
        if (response.transport == CURLE_OK && response.status == 200L) {
            try { detail_payloads[id] = json::parse(response.body); }
            catch (...) { detail_payloads[id] = json::object(); }
        } else {
            detail_payloads[id] = json::object();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }

    auto result = parse_response_payloads(list_payload, detail_payloads, canonical_assets,
                                          retrieved_at_ms, list_response.status,
                                          detail_statuses, retry_count, max_age_ms);
    if (result["provider"].value("status", std::string{}) != "LIVE" &&
        result["provider"].value("status", std::string{}) != "DEGRADED") {
        result["provider"]["error_code"] = "COINRANKING_NO_VALID_ASSET_PRICES";
    }
    return result;
}

} // namespace cfss::coinranking
