#pragma once

#include "cfss/provider_resilience.hpp"

#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <cstdio>
#include <utility>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace cfss::federation {

using json = nlohmann::json;

inline std::string utc_now_iso() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t value = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
#if defined(_WIN32)
    gmtime_s(&utc, &value);
#else
    gmtime_r(&value, &utc);
#endif
    char buffer[32]{};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return std::string{buffer};
}

struct HttpResult {
    long status{0};
    CURLcode transport{CURLE_FAILED_INIT};
    std::string body;
    int attempts{0};
};

inline std::size_t write_body(char* data, std::size_t size, std::size_t count, void* context) {
    if (!context || (size != 0U && count > static_cast<std::size_t>(-1) / size)) return 0U;
    const auto bytes = size * count;
    static_cast<std::string*>(context)->append(data, bytes);
    return bytes;
}

inline HttpResult http_get(std::string_view url, long timeout_seconds = 20L, int max_attempts = 3,
                           const std::vector<std::string>& extra_headers = {}) {
    HttpResult last;
    const std::string url_text{url};
    for (int attempt = 0; attempt < std::max(1, max_attempts); ++attempt) {
        HttpResult result;
        result.attempts = attempt + 1;
        CURL* handle = curl_easy_init();
        if (!handle) throw std::runtime_error("federation_curl_init_failed");
        curl_easy_setopt(handle, CURLOPT_URL, url_text.c_str());
        curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, write_body);
        curl_easy_setopt(handle, CURLOPT_WRITEDATA, &result.body);
        curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, 8L);
        curl_easy_setopt(handle, CURLOPT_TIMEOUT, timeout_seconds);
        curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 0L);
        curl_easy_setopt(handle, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(handle, CURLOPT_SSL_VERIFYHOST, 2L);
        curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(handle, CURLOPT_USERAGENT, "CFSS-provider-federation/21.1");
        curl_slist* headers = nullptr;
        headers = curl_slist_append(headers, "Accept: application/json");
        for (const auto& header : extra_headers) headers = curl_slist_append(headers, header.c_str());
        curl_easy_setopt(handle, CURLOPT_HTTPHEADER, headers);
        result.transport = curl_easy_perform(handle);
        curl_slist_free_all(headers);
        if (result.transport == CURLE_OK) curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &result.status);
        curl_easy_cleanup(handle);
        last = result;
        const bool success = result.transport == CURLE_OK && result.status == 200L;
        // HTTP 429 is not retried blindly: without honoring Retry-After, retries
        // amplify provider throttling and consume quota. The caller records RATE_LIMITED.
        const bool retryable = result.transport != CURLE_OK || result.status == 408L ||
            (result.status >= 500L && result.status <= 599L);
        if (success || !retryable || attempt + 1 >= std::max(1, max_attempts)) return result;
        const auto delay = std::chrono::milliseconds(250 * (1 << std::min(attempt, 3)));
        std::this_thread::sleep_for(delay);
    }
    return last;
}


inline HttpResult http_post_json(std::string_view url, const std::string& body,
                                 const std::vector<std::string>& extra_headers = {},
                                 long timeout_seconds = 20L, int max_attempts = 2) {
    HttpResult last;
    const std::string url_text{url};
    for (int attempt = 0; attempt < std::max(1, max_attempts); ++attempt) {
        HttpResult result;
        result.attempts = attempt + 1;
        CURL* handle = curl_easy_init();
        if (!handle) throw std::runtime_error("federation_curl_init_failed");
        curl_easy_setopt(handle, CURLOPT_URL, url_text.c_str());
        curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, write_body);
        curl_easy_setopt(handle, CURLOPT_WRITEDATA, &result.body);
        curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, 8L);
        curl_easy_setopt(handle, CURLOPT_TIMEOUT, timeout_seconds);
        curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 0L);
        curl_easy_setopt(handle, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(handle, CURLOPT_SSL_VERIFYHOST, 2L);
        curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(handle, CURLOPT_USERAGENT, "CFSS-provider-federation/21.1");
        curl_easy_setopt(handle, CURLOPT_POST, 1L);
        curl_easy_setopt(handle, CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(handle, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
        curl_slist* headers = nullptr;
        headers = curl_slist_append(headers, "Accept: application/json");
        headers = curl_slist_append(headers, "Content-Type: application/json");
        for (const auto& header : extra_headers) headers = curl_slist_append(headers, header.c_str());
        curl_easy_setopt(handle, CURLOPT_HTTPHEADER, headers);
        result.transport = curl_easy_perform(handle);
        curl_slist_free_all(headers);
        if (result.transport == CURLE_OK) curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &result.status);
        curl_easy_cleanup(handle);
        last = result;
        const bool success = result.transport == CURLE_OK && result.status == 200L;
        const bool retryable = result.transport != CURLE_OK || result.status == 408L ||
            (result.status >= 500L && result.status <= 599L);
        if (success || !retryable || attempt + 1 >= std::max(1, max_attempts)) return result;
        std::this_thread::sleep_for(std::chrono::milliseconds(250 * (1 << std::min(attempt, 3))));
    }
    return last;
}

inline cfss::resilience::CircuitBreaker& coinmarketcap_breaker() {
    static cfss::resilience::CircuitBreaker breaker(3U, std::chrono::seconds(60));
    return breaker;
}

inline cfss::resilience::CircuitBreaker& coinpaprika_breaker() {
    static cfss::resilience::CircuitBreaker breaker(3U, std::chrono::seconds(60));
    return breaker;
}

inline cfss::resilience::CircuitBreaker& coinmetrics_community_breaker() {
    static cfss::resilience::CircuitBreaker breaker(3U, std::chrono::seconds(60));
    return breaker;
}

inline cfss::resilience::CircuitBreaker& livecoinwatch_breaker() {
    static cfss::resilience::CircuitBreaker breaker(3U, std::chrono::seconds(60));
    return breaker;
}

inline cfss::resilience::CircuitBreaker& cryptorank_breaker() {
    static cfss::resilience::CircuitBreaker breaker(3U, std::chrono::seconds(60));
    return breaker;
}

inline std::optional<double> numeric_value(const json& value) {
    try {
        if (value.is_number()) {
            const double number = value.get<double>();
            if (std::isfinite(number)) return number;
        }
        if (value.is_string()) {
            const auto raw = value.get<std::string>();
            std::size_t consumed = 0U;
            const double number = std::stod(raw, &consumed);
            if (consumed == raw.size() && std::isfinite(number)) return number;
        }
    } catch (...) {}
    return std::nullopt;
}

inline std::string string_value(const json& value) {
    if (value.is_string()) return value.get<std::string>();
    if (value.is_number_integer()) return std::to_string(value.get<std::int64_t>());
    return {};
}

struct MarketTicker {
    std::string provider_id;
    std::string provider_asset_id;
    std::string symbol;
    std::string name;
    std::string provider_timestamp_utc;
    double price_usd{0.0};
    double market_cap_usd{0.0};
    double volume_24h_usd{0.0};
    std::int64_t rank{0};
    std::string external_asset_id;
};

struct ProviderSnapshot {
    std::string provider_id;
    std::string status{"NOT_TESTED"};
    std::string retrieved_at_utc;
    long http_status{0};
    std::string error;
    std::string endpoint_used;
    std::string freshness_status{"NOT_TESTED"};
    std::string license_status{"NOT_VERIFIED"};
    int request_attempts{0};
    std::vector<MarketTicker> tickers;
    bool production_eligible{false};
    std::string regional_eligibility_status{"UNVERIFIED"};
    std::string eligibility_scope{"NOT_ESTABLISHED"};
};

inline bool provider_is_enabled(const json& provider_policy, const std::string& provider_id) {
    const auto providers = provider_policy.value("providers", json::object());
    const auto policy = providers.value(provider_id, json::object());
    const auto license = policy.value("license_status", std::string{"UNVERIFIED"});
    const auto region = policy.value("regional_eligibility_status", std::string{"UNVERIFIED"});
    const auto contains_unresolved = [](const std::string& value) {
        return value.empty() || value.find("UNVERIFIED") != std::string::npos ||
               value.find("NOT_VERIFIED") != std::string::npos ||
               value.find("PENDING") != std::string::npos ||
               value.find("BLOCKED") != std::string::npos;
    };
    // Production federation is fail-closed: opt-in and a boolean alone never
    // override missing license evidence or unresolved target-jurisdiction review.
    return policy.value("enabled", false) &&
           policy.value("production_eligible", false) &&
           !contains_unresolved(license) &&
           !contains_unresolved(region);
}

inline bool provider_is_diagnostic_enabled(const json& provider_policy, const std::string& provider_id) {
    const auto policy = provider_policy.value("providers", json::object())
        .value(provider_id, json::object());
    const auto is_blocked = [](const std::string& value) {
        return value.find("BLOCKED") != std::string::npos ||
               value.find("PROHIBITED") != std::string::npos ||
               value.find("EXCLUDED_BY_PROVIDER") != std::string::npos;
    };
    const auto license = policy.value("license_status", std::string{});
    const auto region = policy.value("regional_eligibility_status", std::string{});
    return policy.value("diagnostic_enabled", false) &&
           !is_blocked(license) && !is_blocked(region);
}

inline bool provider_should_probe(const json& provider_policy, const std::string& provider_id) {
    return provider_is_enabled(provider_policy, provider_id) ||
           provider_is_diagnostic_enabled(provider_policy, provider_id);
}

inline ProviderSnapshot disabled_provider_snapshot(
    const std::string& provider_id, const json& provider_policy) {
    ProviderSnapshot snapshot;
    snapshot.provider_id = provider_id;
    snapshot.status = "DISABLED_BY_POLICY";
    snapshot.endpoint_used = "no_request_issued";
    snapshot.error = "provider_disabled_by_configuration";
    snapshot.retrieved_at_utc = utc_now_iso();
    const auto policy = provider_policy.value("providers", json::object())
        .value(provider_id, json::object());
    snapshot.license_status = policy.value("license_status", std::string{"NOT_VERIFIED"});
    return snapshot;
}

inline void apply_provider_policy(ProviderSnapshot& snapshot, const json& provider_policy) {
    const auto providers = provider_policy.value("providers", json::object());
    const auto policy = providers.value(snapshot.provider_id, json::object());
    snapshot.production_eligible = provider_is_enabled(provider_policy, snapshot.provider_id);
    snapshot.regional_eligibility_status =
        policy.value("regional_eligibility_status", std::string{"UNVERIFIED"});
    snapshot.eligibility_scope =
        policy.value("eligibility_scope", policy.value("production_eligibility", std::string{"NOT_ESTABLISHED"}));
}

struct ProviderCapability {
    std::string provider_id;
    std::string field;
    std::string market_scope;
    std::string unit;
    std::string quote_currency;
    std::vector<std::string> canonical_assets;
    std::int64_t max_age_ms{0};
    std::int64_t history_days{0};
    std::string license_status{"NOT_VERIFIED"};
    std::string runtime_status{"NOT_TESTED"};
    bool production_eligible{false};
    std::string regional_eligibility_status{"UNVERIFIED"};
    std::string eligibility_scope{"NOT_ESTABLISHED"};
};

struct CanonicalRecord {
    std::string canonical_asset_id;
    std::string canonical_symbol;
    std::string provider_id;
    std::string provider_instrument_id;
    std::string market_scope;
    std::string field;
    double value{0.0};
    std::string unit;
    std::string quote_currency;
    std::string interval;
    std::int64_t event_timestamp_ms{0};
    std::int64_t provider_timestamp_ms{0};
    std::int64_t retrieved_at_ms{0};
    std::string quality_status{"NOT_VERIFIED"};
    std::string data_class{"UNAVAILABLE"};
    std::string license_status{"NOT_VERIFIED"};
    bool production_eligible{false};
};

class ProviderCapabilityRegistry {
public:
    void add(ProviderCapability capability) {
        if (capability.provider_id.empty() || capability.field.empty() ||
            capability.market_scope.empty() || capability.unit.empty() ||
            capability.max_age_ms <= 0 || capability.license_status.empty() ||
            capability.runtime_status.empty()) {
            throw std::invalid_argument("provider_capability_invalid");
        }
        const auto duplicate = std::find_if(entries_.begin(), entries_.end(),
            [&](const ProviderCapability& existing) {
                return existing.provider_id == capability.provider_id &&
                       existing.field == capability.field &&
                       existing.market_scope == capability.market_scope;
            });
        if (duplicate != entries_.end()) throw std::invalid_argument("provider_capability_duplicate");
        entries_.push_back(std::move(capability));
    }

    std::vector<ProviderCapability> eligible(std::string_view field,
                                              std::string_view market_scope,
                                              std::string_view canonical_symbol) const {
        std::vector<ProviderCapability> result;
        for (const auto& item : entries_) {
            const bool asset_supported = item.canonical_assets.empty() ||
                std::find(item.canonical_assets.begin(), item.canonical_assets.end(),
                          canonical_symbol) != item.canonical_assets.end();
            if (item.field == field && item.market_scope == market_scope &&
                asset_supported && item.license_status == "COMPATIBLE" &&
                item.runtime_status == "REACHABLE" && item.production_eligible) {
                result.push_back(item);
            }
        }
        return result;
    }

private:
    std::vector<ProviderCapability> entries_;
};

inline bool fallback_compatible(const CanonicalRecord& required,
                                const CanonicalRecord& candidate,
                                std::int64_t now_ms, std::int64_t max_age_ms) {
    if (max_age_ms <= 0 || required.provider_id.empty() || candidate.provider_id.empty() ||
        required.provider_id == candidate.provider_id || candidate.provider_instrument_id.empty() ||
        required.canonical_asset_id != candidate.canonical_asset_id ||
        required.market_scope != candidate.market_scope ||
        required.field != candidate.field || required.unit != candidate.unit ||
        required.quote_currency != candidate.quote_currency ||
        required.interval != candidate.interval ||
        required.event_timestamp_ms != candidate.event_timestamp_ms ||
        candidate.event_timestamp_ms <= 0 || candidate.provider_timestamp_ms <= 0 ||
        candidate.retrieved_at_ms <= 0 || candidate.provider_timestamp_ms > now_ms ||
        candidate.retrieved_at_ms > now_ms ||
        candidate.quality_status != "VALID" || candidate.data_class != "REAL" ||
        candidate.license_status != "COMPATIBLE" || !candidate.production_eligible) {
        return false;
    }
    return std::isfinite(candidate.value) &&
        now_ms - candidate.provider_timestamp_ms <= max_age_ms &&
        now_ms - candidate.retrieved_at_ms <= max_age_ms;
}

struct AssetIdentity {
    std::string canonical_asset_id;
    std::string canonical_symbol;
    std::string coinmarketcap_id;
    std::string coingecko_id;
    std::string coinpaprika_id;
    std::string canonical_name{};
};

inline const MarketTicker* find_by_provider_id(const ProviderSnapshot& snapshot,
                                                std::string_view provider_asset_id);
inline const MarketTicker* find_by_external_id(const ProviderSnapshot& snapshot,
                                                std::string_view external_asset_id);
inline const MarketTicker* find_by_canonical_identity(const ProviderSnapshot& snapshot,
                                                       const AssetIdentity& identity);
inline const MarketTicker* find_cryptorank_ticker(const ProviderSnapshot& snapshot,
                                                   const AssetIdentity& identity);

inline std::optional<std::int64_t> parse_utc_iso_ms(const std::string& value) {
    if (value.size() < 19U) return std::nullopt;
    std::tm parsed{};
    std::istringstream input{value.substr(0U, 19U)};
    input >> std::get_time(&parsed, "%Y-%m-%dT%H:%M:%S");
    if (input.fail()) return std::nullopt;
#if defined(_WIN32)
    const auto seconds = _mkgmtime(&parsed);
#else
    const auto seconds = timegm(&parsed);
#endif
    if (seconds < 0) return std::nullopt;
    return static_cast<std::int64_t>(seconds) * 1000LL;
}

inline void evaluate_snapshot_freshness(ProviderSnapshot& snapshot,
                                        const std::vector<AssetIdentity>& identities,
                                        std::int64_t now_ms,
                                        std::int64_t max_age_ms) {
    if (snapshot.status != "LIVE_RESPONSE_PARSED") {
        snapshot.freshness_status = "UNAVAILABLE";
        return;
    }
    if (identities.empty() || now_ms <= 0 || max_age_ms <= 0) {
        snapshot.freshness_status = "NOT_TESTED";
        return;
    }
    std::size_t checked = 0U;
    for (const auto& identity : identities) {
        const std::string* provider_id = nullptr;
        if (snapshot.provider_id == "coinmarketcap") provider_id = &identity.coinmarketcap_id;
        else if (snapshot.provider_id == "coingecko") provider_id = &identity.coingecko_id;
        else if (snapshot.provider_id == "coinpaprika") provider_id = &identity.coinpaprika_id;
        else if (snapshot.provider_id == "coinmetrics_community") {
            std::string asset = identity.canonical_symbol;
            std::transform(asset.begin(), asset.end(), asset.begin(),
                [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            const auto* ticker = find_by_provider_id(snapshot, asset);
            if (!ticker || ticker->symbol != identity.canonical_symbol) {
                snapshot.freshness_status = "PARTIAL_COVERAGE";
                return;
            }
            const auto timestamp = parse_utc_iso_ms(ticker->provider_timestamp_utc);
            if (!timestamp) {
                snapshot.freshness_status = "TIMESTAMP_UNAVAILABLE";
                return;
            }
            const auto age = now_ms - *timestamp;
            if (age < -300'000LL || age > max_age_ms) {
                snapshot.freshness_status = "STALE";
                return;
            }
            ++checked;
            continue;
        }
        else if (snapshot.provider_id == "cryptorank") {
            const auto* ticker = find_cryptorank_ticker(snapshot, identity);
            if (!ticker) {
                snapshot.freshness_status = "PARTIAL_COVERAGE";
                return;
            }
            const auto timestamp = parse_utc_iso_ms(ticker->provider_timestamp_utc);
            if (!timestamp) {
                snapshot.freshness_status = "TIMESTAMP_UNAVAILABLE";
                return;
            }
            const auto age = now_ms - *timestamp;
            if (age < -300'000LL || age > max_age_ms) {
                snapshot.freshness_status = "STALE";
                return;
            }
            ++checked;
            continue;
        }
        if (snapshot.provider_id == "coinranking") {
            const auto* ticker = find_by_canonical_identity(snapshot, identity);
            if (!ticker) {
                snapshot.freshness_status = "PARTIAL_COVERAGE";
                return;
            }
            const auto timestamp = parse_utc_iso_ms(ticker->provider_timestamp_utc);
            if (!timestamp) {
                snapshot.freshness_status = "TIMESTAMP_UNAVAILABLE";
                return;
            }
            const auto age = now_ms - *timestamp;
            if (age < -300'000LL || age > max_age_ms) {
                snapshot.freshness_status = "STALE";
                return;
            }
            ++checked;
            continue;
        }
        if (!provider_id) {
            snapshot.freshness_status = "UNSUPPORTED_PROVIDER";
            return;
        }
        const auto* ticker = find_by_provider_id(snapshot, *provider_id);
        if (!ticker || ticker->symbol != identity.canonical_symbol) {
            snapshot.freshness_status = "PARTIAL_COVERAGE";
            return;
        }
        const auto timestamp = parse_utc_iso_ms(ticker->provider_timestamp_utc);
        if (!timestamp) {
            snapshot.freshness_status = "TIMESTAMP_UNAVAILABLE";
            return;
        }
        const auto age = now_ms - *timestamp;
        if (age < -300'000LL || age > max_age_ms) {
            snapshot.freshness_status = "STALE";
            return;
        }
        ++checked;
    }
    snapshot.freshness_status = checked == identities.size() ? "FRESH" : "PARTIAL_COVERAGE";
}

// This is a discovery seed only. Membership is not a production-universe decision.
inline const std::vector<AssetIdentity>& candidate_identity_seed() {
    static const std::vector<AssetIdentity> seed{
        {"cfss:asset:BTC", "BTC", "1", "bitcoin", "btc-bitcoin", "Bitcoin"},
        {"cfss:asset:ETH", "ETH", "1027", "ethereum", "eth-ethereum", "Ethereum"},
        {"cfss:asset:SOL", "SOL", "5426", "solana", "sol-solana", "Solana"},
        {"cfss:asset:BNB", "BNB", "1839", "binancecoin", "bnb-binance-coin", "BNB"},
        {"cfss:asset:XRP", "XRP", "52", "ripple", "xrp-xrp", "XRP"},
        {"cfss:asset:DOGE", "DOGE", "74", "dogecoin", "doge-dogecoin", "Dogecoin"},
        {"cfss:asset:ADA", "ADA", "2010", "cardano", "ada-cardano", "Cardano"},
        {"cfss:asset:LINK", "LINK", "1975", "chainlink", "link-chainlink", "Chainlink"},
        {"cfss:asset:AVAX", "AVAX", "5805", "avalanche-2", "avax-avalanche", "Avalanche"}
    };
    return seed;
}

inline std::vector<MarketTicker> parse_coinmetrics_community(
    const json& payload,
    const std::vector<AssetIdentity>& identities = candidate_identity_seed()) {
    if (!payload.is_object() || !payload.contains("data") || !payload.at("data").is_array())
        throw std::invalid_argument("coinmetrics_community_response_shape_invalid");
    std::vector<MarketTicker> output;
    for (const auto& row : payload.at("data")) {
        if (!row.is_object()) continue;
        const auto asset = string_value(row.value("asset", json{}));
        auto symbol = asset;
        std::transform(symbol.begin(), symbol.end(), symbol.begin(),
            [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
        const auto identity = std::find_if(identities.begin(), identities.end(),
            [&](const AssetIdentity& item) { return item.canonical_symbol == symbol; });
        if (identity == identities.end()) continue;
        const auto price = numeric_value(row.value("ReferenceRateUSD", json{}));
        const auto timestamp = string_value(row.value("time", json{}));
        if (!price || *price <= 0.0 || timestamp.empty() || !parse_utc_iso_ms(timestamp)) continue;
        MarketTicker ticker{
            "coinmetrics_community", asset, symbol, identity->canonical_name,
            timestamp, *price, 0.0, 0.0, 0, ""
        };
        const auto existing = std::find_if(output.begin(), output.end(),
            [&](const MarketTicker& item) { return item.provider_asset_id == asset; });
        if (existing == output.end()) {
            output.push_back(std::move(ticker));
        } else {
            const auto old_time = parse_utc_iso_ms(existing->provider_timestamp_utc);
            const auto new_time = parse_utc_iso_ms(timestamp);
            if (new_time && (!old_time || *new_time > *old_time)) *existing = std::move(ticker);
        }
    }
    return output;
}

inline std::vector<MarketTicker> parse_coinmarketcap(const json& payload) {
    if (!payload.is_object() || !payload.contains("data") ||
        (!payload.at("data").is_array() && !payload.at("data").is_object())) {
        throw std::invalid_argument("coinmarketcap_response_shape_invalid");
    }
    std::vector<MarketTicker> output;
    const auto parse_row = [&](const json& row) {
        if (!row.is_object()) return;
        const json* quote_pointer = row.contains("quote") ? &row.at("quote") :
            (row.contains("quotes") ? &row.at("quotes") : nullptr);
        if (!quote_pointer) return;
        const json* usd_pointer = nullptr;
        const auto& quote = *quote_pointer;
        if (quote.is_array()) {
            for (const auto& quote_row : quote) {
                if (quote_row.is_object() && string_value(quote_row.value("symbol", json{})) == "USD") {
                    usd_pointer = &quote_row;
                    break;
                }
            }
        } else if (quote.is_object() && quote.contains("USD")) {
            usd_pointer = &quote.at("USD");
        }
        if (!usd_pointer) return;
        const auto& usd = *usd_pointer;
        const auto price = numeric_value(usd.value("price", json{}));
        const auto market_cap = numeric_value(usd.value("market_cap", json{}));
        const auto volume = numeric_value(usd.value("volume_24h", json{}));
        const auto id = string_value(row.value("id", json{}));
        const auto symbol = string_value(row.value("symbol", json{}));
        if (!price || !market_cap || !volume || id.empty() || symbol.empty() ||
            *price <= 0.0 || *market_cap < 0.0 || *volume < 0.0) return;
        output.push_back({
            "coinmarketcap", id, symbol, string_value(row.value("name", json{})),
            string_value(usd.value("last_updated", json{})), *price, *market_cap, *volume,
            row.value("cmc_rank", std::int64_t{0}), ""
        });
    };
    const auto& data = payload.at("data");
    if (data.is_array()) {
        for (const auto& row : data) parse_row(row);
    } else {
        for (const auto& item : data.items()) parse_row(item.value());
    }
    return output;
}

inline std::string epoch_seconds_to_utc_iso(std::int64_t seconds) {
    if (seconds <= 0) return {};
    const std::time_t raw = static_cast<std::time_t>(seconds);
    std::tm tm_value{};
#if defined(_WIN32)
    if (gmtime_s(&tm_value, &raw) != 0) return {};
#else
    if (!gmtime_r(&raw, &tm_value)) return {};
#endif
    char buffer[32]{};
    if (std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tm_value) == 0U) return {};
    return std::string{buffer};
}

inline std::optional<MarketTicker> parse_coinranking_coin_detail(const json& payload) {
    if (!payload.is_object() || !payload.contains("data") ||
        !payload.at("data").is_object() || !payload.at("data").contains("coin") ||
        !payload.at("data").at("coin").is_object()) return std::nullopt;
    const auto& coin = payload.at("data").at("coin");
    const auto uuid = string_value(coin.value("uuid", json{}));
    const auto symbol = string_value(coin.value("symbol", json{}));
    const auto name = string_value(coin.value("name", json{}));
    const auto price = numeric_value(coin.value("price", json{}));
    const auto market_cap = numeric_value(coin.value("marketCap", json{}));
    const auto volume = numeric_value(coin.value("24hVolume", json{}));
    const auto price_at = numeric_value(coin.value("priceAt", json{}));
    if (uuid.empty() || symbol.empty() || name.empty() ||
        !price || !market_cap || !volume || !price_at ||
        *price <= 0.0 || *market_cap < 0.0 || *volume < 0.0 || *price_at <= 0.0) {
        return std::nullopt;
    }
    const auto timestamp = epoch_seconds_to_utc_iso(static_cast<std::int64_t>(*price_at));
    if (timestamp.empty()) return std::nullopt;
    return MarketTicker{
        "coinranking", uuid, symbol, name, timestamp, *price, *market_cap, *volume,
        coin.value("rank", std::int64_t{0}), ""
    };
}

inline std::vector<MarketTicker> parse_coinpaprika(const json& payload) {
    if (!payload.is_array()) throw std::invalid_argument("coinpaprika_response_shape_invalid");
    std::vector<MarketTicker> output;
    for (const auto& row : payload) {
        if (!row.is_object() || !row.contains("quotes") || !row.at("quotes").is_object() ||
            !row.at("quotes").contains("USD")) continue;
        const auto& usd = row.at("quotes").at("USD");
        const auto price = numeric_value(usd.value("price", json{}));
        const auto market_cap = numeric_value(usd.value("market_cap", json{}));
        const auto volume = numeric_value(usd.value("volume_24h", json{}));
        const auto id = string_value(row.value("id", json{}));
        const auto symbol = string_value(row.value("symbol", json{}));
        if (!price || !market_cap || !volume || id.empty() || symbol.empty() ||
            *price <= 0.0 || *market_cap < 0.0 || *volume < 0.0) continue;
        output.push_back({
            "coinpaprika", id, symbol, string_value(row.value("name", json{})),
            string_value(row.value("last_updated", json{})), *price, *market_cap, *volume,
            row.value("rank", std::int64_t{0}), ""
        });
    }
    return output;
}


inline std::optional<MarketTicker> parse_livecoinwatch_history(
    const json& payload, const std::string& expected_code) {
    if (!payload.is_object() || !payload.contains("history") || !payload.at("history").is_array() ||
        payload.at("history").empty()) return std::nullopt;
    const auto name = string_value(payload.value("name", json{}));
    const auto code = string_value(payload.value("code", json{}));
    const auto rank = payload.value("rank", std::int64_t{0});
    const auto& history = payload.at("history");
    const json* latest = nullptr;
    std::int64_t latest_ms = 0;
    for (const auto& row : history) {
        if (!row.is_object()) continue;
        const auto date = numeric_value(row.value("date", json{}));
        if (!date || *date <= 0.0) continue;
        const auto timestamp = static_cast<std::int64_t>(*date);
        if (timestamp > latest_ms) { latest_ms = timestamp; latest = &row; }
    }
    if (!latest || name.empty() || code.empty() || code != expected_code) return std::nullopt;
    const auto price = numeric_value(latest->value("rate", json{}));
    const auto market_cap = numeric_value(latest->value("cap", json{}));
    const auto volume = numeric_value(latest->value("volume", json{}));
    if (!price || !market_cap || !volume || *price <= 0.0 || *market_cap < 0.0 || *volume < 0.0)
        return std::nullopt;
    const auto timestamp_utc = epoch_seconds_to_utc_iso(latest_ms / 1000LL);
    if (timestamp_utc.empty()) return std::nullopt;
    return MarketTicker{"livecoinwatch", code, code, name, timestamp_utc,
        *price, *market_cap, *volume, rank, ""};
}

inline ProviderSnapshot fetch_livecoinwatch(const std::string& api_key) {
    ProviderSnapshot snapshot;
    snapshot.provider_id = "livecoinwatch";
    snapshot.license_status = "API_ATTRIBUTION_REQUIRED";
    snapshot.endpoint_used = "coins_single_history";
    snapshot.retrieved_at_utc = utc_now_iso();
    snapshot.regional_eligibility_status = "UNVERIFIED";
    snapshot.eligibility_scope = "PRIVATE_SIGNAL_COMPUTATION_ONLY_PENDING_REGIONAL_REVIEW";
    if (api_key.empty()) {
        snapshot.status = "NOT_CONFIGURED";
        snapshot.error = "livecoinwatch_api_key_missing";
        return snapshot;
    }
    auto& breaker = livecoinwatch_breaker();
    if (!breaker.allow_request()) {
        snapshot.status = "PROVIDER_CIRCUIT_OPEN";
        snapshot.error = "livecoinwatch_circuit_open";
        return snapshot;
    }
    const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const auto start_ms = now_ms - 60LL * 60LL * 1000LL;
    const std::vector<std::string> headers{"x-api-key: " + api_key};
    const std::vector<std::string> codes{"BTC","ETH","SOL","BNB","XRP","DOGE","ADA","LINK","AVAX"};
    std::size_t valid = 0U;
    for (const auto& code : codes) {
        const json request = {
            {"currency","USD"},{"code",code},{"start",start_ms},{"end",now_ms},{"meta",true}
        };
        const auto response = http_post_json(
            "https://api.livecoinwatch.com/coins/single/history", request.dump(), headers, 20L, 2);
        snapshot.http_status = response.status;
        snapshot.request_attempts += response.attempts;
        if (response.transport != CURLE_OK || response.status != 200L) {
            snapshot.error = "livecoinwatch_transport_or_http_error:" + std::to_string(response.status);
            if (response.status == 401L || response.status == 403L) snapshot.status = "PROVIDER_AUTH_OR_ACCESS_FAILED";
            else if (response.status == 429L) snapshot.status = "PROVIDER_RATE_LIMITED";
            else snapshot.status = "UNAVAILABLE";
            breaker.record_failure();
            return snapshot;
        }
        try {
            const auto payload = json::parse(response.body);
            const auto ticker = parse_livecoinwatch_history(payload, code);
            if (!ticker) {
                snapshot.status = "FAILED";
                snapshot.error = "livecoinwatch_history_payload_invalid:" + code;
                breaker.record_failure();
                return snapshot;
            }
            const auto source_ms = parse_utc_iso_ms(ticker->provider_timestamp_utc);
            if (!source_ms || now_ms - *source_ms < -300'000LL || now_ms - *source_ms > 15LL * 60LL * 1000LL) {
                snapshot.status = "STALE";
                snapshot.freshness_status = "STALE";
                snapshot.error = "livecoinwatch_history_point_outside_15m_freshness_window:" + code;
                breaker.record_failure();
                return snapshot;
            }
            snapshot.tickers.push_back(*ticker);
            ++valid;
        } catch (const std::exception& error) {
            snapshot.status = "FAILED";
            snapshot.error = std::string{"livecoinwatch_parse_failed:"} + error.what();
            breaker.record_failure();
            return snapshot;
        }
        // Free tier is documented at 1 request per second; honor that ceiling.
        if (code != codes.back()) std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    }
    snapshot.status = valid == codes.size() ? "LIVE_RESPONSE_PARSED" : "PARTIAL";
    snapshot.freshness_status = valid == codes.size() ? "FRESH" : "DEGRADED";
    if (valid == codes.size()) breaker.record_success();
    else breaker.record_failure();
    return snapshot;
}

inline ProviderSnapshot fetch_coinmarketcap() {
    ProviderSnapshot snapshot;
    snapshot.provider_id = "coinmarketcap";
    snapshot.retrieved_at_utc = utc_now_iso();
    auto& breaker = coinmarketcap_breaker();
    if (!breaker.allow_request()) {
        snapshot.status = "PROVIDER_CIRCUIT_OPEN";
        snapshot.error = "coinmarketcap_circuit_open";
        return snapshot;
    }

    const char* key_value = std::getenv("CMC_PRO_API_KEY");
    const bool authenticated = key_value && !std::string_view{key_value}.empty();
    if (!authenticated) {
        snapshot.license_status = "KEYLESS_EVALUATION_ONLY";
        snapshot.endpoint_used = "public_api_v2_simple_price_not_polled";
        snapshot.status = "NOT_CONFIGURED";
        snapshot.error = "coinmarketcap_api_key_missing;keyless_evaluation_not_used_in_production";
        return snapshot;
    }
    snapshot.license_status = "PERSONAL_FREE_BASIC_API_KEY";
    snapshot.endpoint_used = "v1_quotes_latest_authenticated";
    const std::vector<std::string> headers{
        "X-CMC_PRO_API_KEY: " + std::string{key_value}
    };
    const std::string url =
        "https://pro-api.coinmarketcap.com/v1/cryptocurrency/quotes/latest"
        "?id=1,1027,5426,1839,52,74,2010,1975,5805&convert=USD";

    const auto response = http_get(url, 20L, 3, headers);
    snapshot.request_attempts = response.attempts;
    snapshot.http_status = response.status;
    if (response.transport != CURLE_OK || response.status != 200L) {
        snapshot.status = response.status == 429L ? "PROVIDER_RATE_LIMITED" :
            (response.status == 401L ? "PROVIDER_AUTH_FAILED" :
            (response.status == 403L ? "PROVIDER_BLOCKED" : "UNAVAILABLE"));
        snapshot.error = authenticated
            ? "coinmarketcap_authenticated_quotes_unavailable"
            : "coinmarketcap_keyless_simple_price_unavailable";
        breaker.record_failure();
        return snapshot;
    }
    try {
        const auto payload = json::parse(response.body);
        snapshot.tickers = parse_coinmarketcap(payload);
        snapshot.status = snapshot.tickers.empty() ? "FAILED" : "LIVE_RESPONSE_PARSED";
        if (snapshot.tickers.empty()) {
            snapshot.error = "coinmarketcap_no_valid_tickers";
            breaker.record_failure();
        } else {
            breaker.record_success();
        }
    } catch (const std::exception& error) {
        snapshot.status = "FAILED";
        snapshot.error = std::string{"coinmarketcap_parse_failed:"} + error.what();
        breaker.record_failure();
    }
    return snapshot;
}

inline std::vector<MarketTicker> parse_coingecko(const json& payload) {
    if (!payload.is_array()) throw std::invalid_argument("coingecko_response_shape_invalid");
    std::vector<MarketTicker> output;
    for (const auto& row : payload) {
        if (!row.is_object()) continue;
        const auto price = numeric_value(row.value("current_price", json{}));
        const auto market_cap = numeric_value(row.value("market_cap", json{}));
        const auto volume = numeric_value(row.value("total_volume", json{}));
        const auto id = string_value(row.value("id", json{}));
        auto symbol = string_value(row.value("symbol", json{}));
        std::transform(symbol.begin(), symbol.end(), symbol.begin(),
            [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
        if (!price || !market_cap || !volume || id.empty() || symbol.empty() ||
            *price <= 0.0 || *market_cap < 0.0 || *volume < 0.0) continue;
        output.push_back({
            "coingecko", id, symbol, string_value(row.value("name", json{})),
            string_value(row.value("last_updated", json{})), *price, *market_cap, *volume,
            row.value("market_cap_rank", std::int64_t{0}), ""
        });
    }
    return output;
}

// CoinGecko's published API/website terms exclude users domiciled or residing
// in listed excluded jurisdictions. Do not issue HTTP requests from the
// production pipeline; HTTP reachability is not contractual eligibility.
inline ProviderSnapshot fetch_coingecko() {
    return ProviderSnapshot{
        "coingecko", "DISABLED_BY_PROVIDER_TERMS", utc_now_iso(),
        0, "provider_terms_exclude_residents_of_listed_jurisdictions",
        "disabled_without_request", "UNAVAILABLE", "EXCLUDED_COUNTRY_TERMS",
        0, {}
    };
}

inline ProviderSnapshot fetch_coinpaprika() {
    ProviderSnapshot snapshot;
    snapshot.provider_id = "coinpaprika";
    snapshot.license_status = "PERSONAL_USE_ONLY";
    snapshot.endpoint_used = "tickers";
    snapshot.retrieved_at_utc = utc_now_iso();
    auto& breaker = coinpaprika_breaker();
    if (!breaker.allow_request()) {
        snapshot.status = "PROVIDER_CIRCUIT_OPEN";
        snapshot.error = "coinpaprika_circuit_open";
        return snapshot;
    }
    const auto response = http_get("https://api.coinpaprika.com/v1/tickers?quotes=USD");
    snapshot.http_status = response.status;
    snapshot.request_attempts = response.attempts;
    if (response.transport != CURLE_OK || response.status != 200L) {
        snapshot.status = response.status == 429L ? "PROVIDER_RATE_LIMITED" : "UNAVAILABLE";
        breaker.record_failure();
        snapshot.status = response.status == 403L ? "PROVIDER_BLOCKED" :
            (response.status == 429L ? "PROVIDER_RATE_LIMITED" : "UNAVAILABLE");
        snapshot.error = std::string{"coinpaprika_transport_or_http_error:"} +
            std::to_string(response.status) + ":" + curl_easy_strerror(response.transport);
        return snapshot;
    }
    try {
        const auto payload = json::parse(response.body);
        snapshot.tickers = parse_coinpaprika(payload);
        snapshot.status = snapshot.tickers.empty() ? "FAILED" : "LIVE_RESPONSE_PARSED";
        snapshot.freshness_status = "NOT_TESTED";
        if (snapshot.tickers.empty()) snapshot.error = "coinpaprika_no_valid_tickers";
        if (snapshot.tickers.empty()) breaker.record_failure();
        else breaker.record_success();
    } catch (const std::exception& error) {
        snapshot.status = "FAILED";
        snapshot.error = std::string{"coinpaprika_parse_failed:"} + error.what();
        breaker.record_failure();
    }
    return snapshot;
}

inline json coinranking_quota_budget() {
    constexpr std::int64_t monthly_free_calls = 5000;
    constexpr std::int64_t assets_per_scan = 9;
    constexpr std::int64_t listing_calls_per_scan = 1;
    constexpr std::int64_t max_attempts_per_request = 2;
    constexpr std::int64_t scans_per_day = 6;
    constexpr std::int64_t days_per_budget_month = 31;
    constexpr std::int64_t calls_per_scan = listing_calls_per_scan + assets_per_scan;
    constexpr std::int64_t worst_case_calls_per_scan = calls_per_scan * max_attempts_per_request;
    constexpr std::int64_t worst_case_monthly_calls =
        worst_case_calls_per_scan * scans_per_day * days_per_budget_month;
    return {
        {"monthly_free_call_limit", monthly_free_calls},
        {"expected_calls_per_scan", calls_per_scan},
        {"max_attempts_per_request", max_attempts_per_request},
        {"worst_case_calls_per_scan", worst_case_calls_per_scan},
        {"scans_per_day", scans_per_day},
        {"budget_days", days_per_budget_month},
        {"worst_case_monthly_calls", worst_case_monthly_calls},
        {"remaining_monthly_headroom", monthly_free_calls - worst_case_monthly_calls},
        {"within_free_quota", worst_case_monthly_calls <= monthly_free_calls}
    };
}

inline ProviderSnapshot fetch_coinmetrics_community(
    const std::vector<AssetIdentity>& identities = candidate_identity_seed()) {
    ProviderSnapshot snapshot;
    snapshot.provider_id = "coinmetrics_community";
    snapshot.license_status = "CC_BY_NC_4_0_NONCOMMERCIAL";
    snapshot.endpoint_used = "v4_timeseries_asset_metrics_reference_rate_1m";
    snapshot.retrieved_at_utc = utc_now_iso();
    snapshot.regional_eligibility_status = "NOT_VERIFIED";
    snapshot.eligibility_scope = "PRIVATE_NONCOMMERCIAL_RESEARCH_ONLY_ATTRIBUTION_REQUIRED";
    auto& breaker = coinmetrics_community_breaker();
    if (!breaker.allow_request()) {
        snapshot.status = "PROVIDER_CIRCUIT_OPEN";
        snapshot.error = "coinmetrics_community_circuit_open";
        return snapshot;
    }
    const auto now_seconds = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const auto start_time = epoch_seconds_to_utc_iso(now_seconds - 30LL * 60LL);
    const auto end_time = epoch_seconds_to_utc_iso(now_seconds);
    std::string assets;
    for (std::size_t i = 0; i < identities.size(); ++i) {
        if (i != 0U) assets += "%2C";
        std::string symbol = identities[i].canonical_symbol;
        std::transform(symbol.begin(), symbol.end(), symbol.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        assets += symbol;
    }
    const std::string url =
        "https://community-api.coinmetrics.io/v4/timeseries/asset-metrics?assets=" + assets +
        "&metrics=ReferenceRateUSD&frequency=1m&start_time=" + start_time +
        "&end_time=" + end_time + "&page_size=1000";
    const auto response = http_get(url, 20L, 2);
    snapshot.http_status = response.status;
    snapshot.request_attempts = response.attempts;
    if (response.transport != CURLE_OK || response.status != 200L) {
        snapshot.status = response.status == 401L ? "PROVIDER_AUTH_FAILED" :
            (response.status == 403L ? "PROVIDER_BLOCKED" :
            (response.status == 429L ? "PROVIDER_RATE_LIMITED" : "UNAVAILABLE"));
        snapshot.error = "coinmetrics_community_transport_or_http_error:" +
            std::to_string(response.status) + ":" + curl_easy_strerror(response.transport);
        breaker.record_failure();
        return snapshot;
    }
    try {
        snapshot.tickers = parse_coinmetrics_community(json::parse(response.body), identities);
        snapshot.status = snapshot.tickers.empty() ? "FAILED" : "LIVE_RESPONSE_PARSED";
        if (snapshot.tickers.empty()) {
            snapshot.error = "coinmetrics_community_no_valid_reference_rates";
            breaker.record_failure();
        } else {
            breaker.record_success();
        }
    } catch (const std::exception& error) {
        snapshot.status = "FAILED";
        snapshot.error = std::string{"coinmetrics_community_parse_failed:"} + error.what();
        breaker.record_failure();
    }
    return snapshot;
}

inline json cryptorank_quota_budget() {
    constexpr std::int64_t monthly_free_credits = 10000;
    constexpr std::int64_t daily_free_credits = 400;
    constexpr std::int64_t calls_per_day = 6;
    constexpr std::int64_t days_per_month = 31;
    constexpr std::int64_t max_attempts_per_request = 2;
    constexpr std::int64_t worst_case_monthly_calls =
        calls_per_day * days_per_month * max_attempts_per_request;
    return {
        {"monthly_free_credits", monthly_free_credits},
        {"daily_free_credits", daily_free_credits},
        {"rate_limit_calls_per_minute", 10},
        {"expected_monthly_calls_at_four_hour_cron", calls_per_day * days_per_month},
        {"max_attempts_per_request", max_attempts_per_request},
        {"worst_case_monthly_calls", worst_case_monthly_calls},
        {"within_daily_free_quota", calls_per_day * max_attempts_per_request <= daily_free_credits},
        {"within_monthly_free_quota", worst_case_monthly_calls <= monthly_free_credits}
    };
}

inline std::vector<MarketTicker> parse_cryptorank(const json& payload) {
    if (!payload.is_object() || !payload.contains("data") || !payload.at("data").is_array())
        throw std::invalid_argument("cryptorank_response_shape_invalid");
    std::vector<MarketTicker> output;
    for (const auto& row : payload.at("data")) {
        if (!row.is_object()) continue;
        const auto id = string_value(row.value("id", json{}));
        auto symbol = string_value(row.value("symbol", json{}));
        const auto name = string_value(row.value("name", json{}));
        const auto price = numeric_value(row.value("price", json{}));
        const auto market_cap = numeric_value(row.value("marketCap", json{}));
        const auto volume = numeric_value(row.value("volume24h", json{}));
        if (id.empty() || symbol.empty() || name.empty() || !price || !market_cap || !volume ||
            *price <= 0.0 || *market_cap < 0.0 || *volume < 0.0) continue;
        std::transform(symbol.begin(), symbol.end(), symbol.begin(),
            [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
        std::string timestamp;
        const auto raw_time = numeric_value(row.value("lastUpdated", json{}));
        if (raw_time && *raw_time > 1'000'000'000.0) {
            const auto seconds = static_cast<std::int64_t>(*raw_time > 1'000'000'000'000.0
                ? *raw_time / 1000.0 : *raw_time);
            timestamp = epoch_seconds_to_utc_iso(seconds);
        } else {
            timestamp = string_value(row.value("lastUpdated", json{}));
        }
        if (timestamp.empty()) continue;
        output.push_back({"cryptorank", id, symbol, name, timestamp,
            *price, *market_cap, *volume, row.value("rank", std::int64_t{0}), ""});
    }
    return output;
}

inline ProviderSnapshot fetch_cryptorank(const std::string& api_key) {
    ProviderSnapshot snapshot;
    snapshot.provider_id = "cryptorank";
    snapshot.license_status = "CC_BY_NC_SA_4_0_NONCOMMERCIAL";
    snapshot.endpoint_used = "v2_currencies_symbol_filter";
    snapshot.retrieved_at_utc = utc_now_iso();
    snapshot.regional_eligibility_status = "NOT_VERIFIED";
    snapshot.eligibility_scope = "NONCOMMERCIAL_PRIVATE_USE_ONLY_PENDING_REVIEW";
    if (api_key.empty()) {
        snapshot.status = "NOT_CONFIGURED";
        snapshot.error = "cryptorank_api_key_missing";
        return snapshot;
    }
    auto& breaker = cryptorank_breaker();
    if (!breaker.allow_request()) {
        snapshot.status = "PROVIDER_CIRCUIT_OPEN";
        snapshot.error = "cryptorank_circuit_open";
        return snapshot;
    }
    const std::vector<std::string> headers{"X-Api-Key: " + api_key};
    const auto response = http_get(
        "https://api.cryptorank.io/v2/currencies?symbol=BTC,ETH,SOL,BNB,XRP,DOGE,ADA,LINK,AVAX&fiat=USD&limit=100",
        20L, 2, headers);
    snapshot.http_status = response.status;
    snapshot.request_attempts = response.attempts;
    if (response.transport != CURLE_OK || response.status != 200L) {
        snapshot.status = response.status == 401L ? "PROVIDER_AUTH_FAILED" :
            (response.status == 403L ? "PROVIDER_BLOCKED" :
            (response.status == 429L ? "PROVIDER_RATE_LIMITED" : "UNAVAILABLE"));
        snapshot.error = "cryptorank_transport_or_http_error:" + std::to_string(response.status);
        breaker.record_failure();
        return snapshot;
    }
    try {
        snapshot.tickers = parse_cryptorank(json::parse(response.body));
        snapshot.status = snapshot.tickers.empty() ? "FAILED" : "LIVE_RESPONSE_PARSED";
        if (snapshot.tickers.empty()) {
            snapshot.error = "cryptorank_no_valid_tickers";
            breaker.record_failure();
        } else breaker.record_success();
    } catch (const std::exception& error) {
        snapshot.status = "FAILED";
        snapshot.error = std::string{"cryptorank_parse_failed:"} + error.what();
        breaker.record_failure();
    }
    return snapshot;
}

inline ProviderSnapshot fetch_cryptorank() {
    const char* key = std::getenv("CRYPTORANK_API_KEY");
    return fetch_cryptorank(key ? std::string{key} : std::string{});
}

inline ProviderSnapshot fetch_coinranking(
    const std::vector<AssetIdentity>& identities = candidate_identity_seed()) {
    ProviderSnapshot snapshot;
    snapshot.provider_id = "coinranking";
    snapshot.license_status = "PERSONAL_INTERNAL_USE_FREE_PLAN";
    snapshot.endpoint_used = "coins+coin_details";
    snapshot.retrieved_at_utc = utc_now_iso();

    const char* key_value = std::getenv("COINRANKING_API_KEY");
    if (!key_value || std::string_view{key_value}.empty()) {
        snapshot.status = "NOT_CONFIGURED";
        snapshot.error = "coinranking_api_key_missing";
        return snapshot;
    }
    const std::string api_key{key_value};
    const std::vector<std::string> headers{"x-access-token: " + api_key};
    const auto listing = http_get(
        "https://api.coinranking.com/v2/coins?limit=100&orderBy=marketCap&orderDirection=desc",
        20L, 2, headers);
    snapshot.request_attempts = listing.attempts;
    snapshot.http_status = listing.status;
    if (listing.transport != CURLE_OK || listing.status != 200L) {
        snapshot.status = listing.status == 401L ? "PROVIDER_AUTH_FAILED" :
            (listing.status == 403L ? "PROVIDER_PLAN_RESTRICTED" :
            (listing.status == 429L ? "PROVIDER_RATE_LIMITED" : "UNAVAILABLE"));
        snapshot.error = "coinranking_coin_list_request_failed";
        return snapshot;
    }

    try {
        const auto payload = json::parse(listing.body);
        if (!payload.contains("data") || !payload.at("data").is_object() ||
            !payload.at("data").contains("coins") || !payload.at("data").at("coins").is_array()) {
            snapshot.status = "FAILED";
            snapshot.error = "coinranking_coin_list_shape_invalid";
            return snapshot;
        }
        const auto& coins = payload.at("data").at("coins");
        std::size_t missing = 0U;
        for (const auto& identity : identities) {
            const json* found = nullptr;
            bool ambiguous = false;
            for (const auto& coin : coins) {
                if (!coin.is_object() ||
                    string_value(coin.value("symbol", json{})) != identity.canonical_symbol ||
                    string_value(coin.value("name", json{})) != identity.canonical_name) {
                    continue;
                }
                if (found) {
                    ambiguous = true;
                    break;
                }
                found = &coin;
            }
            if (!found || ambiguous) {
                ++missing;
                continue;
            }
            const auto uuid = string_value(found->value("uuid", json{}));
            if (uuid.empty()) {
                ++missing;
                continue;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            const auto detail = http_get(
                std::string{"https://api.coinranking.com/v2/coin/"} + uuid, 20L, 2, headers);
            snapshot.request_attempts += detail.attempts;
            snapshot.http_status = detail.status;
            if (detail.transport != CURLE_OK || detail.status != 200L) {
                ++missing;
                continue;
            }
            const auto parsed = parse_coinranking_coin_detail(json::parse(detail.body));
            if (!parsed || parsed->symbol != identity.canonical_symbol ||
                parsed->name != identity.canonical_name) {
                ++missing;
                continue;
            }
            snapshot.tickers.push_back(*parsed);
        }
        snapshot.status = snapshot.tickers.empty() ? "FAILED" : "LIVE_RESPONSE_PARSED";
        if (missing > 0U) {
            snapshot.error = "coinranking_candidate_coverage_partial:" +
                std::to_string(snapshot.tickers.size()) + "/" + std::to_string(identities.size());
        }
        return snapshot;
    } catch (const std::exception& error) {
        snapshot.status = "FAILED";
        snapshot.error = std::string{"coinranking_parse_failed:"} + error.what();
        return snapshot;
    }
}

inline const MarketTicker* find_by_provider_id(const ProviderSnapshot& snapshot,
                                                std::string_view provider_asset_id) {
    const auto found = std::find_if(snapshot.tickers.begin(), snapshot.tickers.end(),
        [&](const MarketTicker& ticker) { return ticker.provider_asset_id == provider_asset_id; });
    return found == snapshot.tickers.end() ? nullptr : &*found;
}

inline const MarketTicker* find_by_external_id(const ProviderSnapshot& snapshot,
                                                std::string_view external_asset_id) {
    const auto found = std::find_if(snapshot.tickers.begin(), snapshot.tickers.end(),
        [&](const MarketTicker& ticker) { return ticker.external_asset_id == external_asset_id; });
    return found == snapshot.tickers.end() ? nullptr : &*found;
}


inline const MarketTicker* find_by_canonical_identity(const ProviderSnapshot& snapshot,
                                                       const AssetIdentity& identity) {
    if (identity.canonical_name.empty()) return nullptr;
    const MarketTicker* match = nullptr;
    for (const auto& ticker : snapshot.tickers) {
        if (ticker.symbol != identity.canonical_symbol || ticker.name != identity.canonical_name)
            continue;
        if (match) return nullptr; // ambiguous duplicate identity: fail closed
        match = &ticker;
    }
    return match;
}

inline const MarketTicker* find_cryptorank_ticker(const ProviderSnapshot& snapshot,
                                                   const AssetIdentity& identity) {
    return find_by_canonical_identity(snapshot, identity);
}

struct CrossProviderReference {
    std::string canonical_asset_id;
    std::string canonical_symbol;
    std::string classification{"UNAVAILABLE"};
    double coinmarketcap_price_usd{0.0};
    double coingecko_price_usd{0.0};
    double coinpaprika_price_usd{0.0};
    double coinranking_price_usd{0.0};
    double price_difference_bps{0.0};
    double coinmarketcap_market_cap_usd{0.0};
    double coingecko_market_cap_usd{0.0};
    double coinpaprika_market_cap_usd{0.0};
    double coinranking_market_cap_usd{0.0};
    double coinmarketcap_volume_24h_usd{0.0};
    double coingecko_volume_24h_usd{0.0};
    double coinpaprika_volume_24h_usd{0.0};
    double coinranking_volume_24h_usd{0.0};
    double cryptorank_price_usd{0.0};
    double cryptorank_market_cap_usd{0.0};
    double cryptorank_volume_24h_usd{0.0};
};

inline std::vector<CrossProviderReference> compare_candidate_references(
    const ProviderSnapshot& cmc, const ProviderSnapshot& paprika,
    const std::vector<AssetIdentity>& identities = candidate_identity_seed()) {
    std::vector<CrossProviderReference> output;
    for (const auto& identity : identities) {
        CrossProviderReference row;
        row.canonical_asset_id = identity.canonical_asset_id;
        row.canonical_symbol = identity.canonical_symbol;
        const auto* a = find_by_provider_id(cmc, identity.coinmarketcap_id);
        const auto* b = find_by_provider_id(paprika, identity.coinpaprika_id);
        if (a && b && a->symbol == identity.canonical_symbol && b->symbol == identity.canonical_symbol) {
            row.classification = "TWO_SOURCE_IDENTITY_MATCHED";
            row.coinmarketcap_price_usd = a->price_usd;
            row.coinpaprika_price_usd = b->price_usd;
            const double midpoint = (a->price_usd + b->price_usd) / 2.0;
            row.price_difference_bps = midpoint > 0.0
                ? std::abs(a->price_usd - b->price_usd) / midpoint * 10000.0 : 0.0;
            row.coinmarketcap_market_cap_usd = a->market_cap_usd;
            row.coinpaprika_market_cap_usd = b->market_cap_usd;
            row.coinmarketcap_volume_24h_usd = a->volume_24h_usd;
            row.coinpaprika_volume_24h_usd = b->volume_24h_usd;
        } else if (a || b) {
            row.classification = "ONE_SOURCE_IDENTITY_MATCHED";
            if (a) {
                row.coinmarketcap_price_usd = a->price_usd;
                row.coinmarketcap_market_cap_usd = a->market_cap_usd;
                row.coinmarketcap_volume_24h_usd = a->volume_24h_usd;
            }
            if (b) {
                row.coinpaprika_price_usd = b->price_usd;
                row.coinpaprika_market_cap_usd = b->market_cap_usd;
                row.coinpaprika_volume_24h_usd = b->volume_24h_usd;
            }
        }
        output.push_back(std::move(row));
    }
    return output;
}

inline std::vector<CrossProviderReference> compare_cmc_coingecko_references(
    const ProviderSnapshot& cmc, const ProviderSnapshot& gecko,
    const std::vector<AssetIdentity>& identities = candidate_identity_seed()) {
    std::vector<CrossProviderReference> output;
    for (const auto& identity : identities) {
        CrossProviderReference row;
        row.canonical_asset_id = identity.canonical_asset_id;
        row.canonical_symbol = identity.canonical_symbol;
        const auto* a = find_by_provider_id(cmc, identity.coinmarketcap_id);
        const auto* b = find_by_provider_id(gecko, identity.coingecko_id);
        if (a && b && a->symbol == identity.canonical_symbol && b->symbol == identity.canonical_symbol) {
            row.classification = "TWO_SOURCE_IDENTITY_MATCHED";
            row.coinmarketcap_price_usd = a->price_usd;
            row.coingecko_price_usd = b->price_usd;
            const double midpoint = (a->price_usd + b->price_usd) / 2.0;
            row.price_difference_bps = midpoint > 0.0
                ? std::abs(a->price_usd - b->price_usd) / midpoint * 10000.0 : 0.0;
            row.coinmarketcap_market_cap_usd = a->market_cap_usd;
            row.coingecko_market_cap_usd = b->market_cap_usd;
            row.coinmarketcap_volume_24h_usd = a->volume_24h_usd;
            row.coingecko_volume_24h_usd = b->volume_24h_usd;
        } else if (a || b) {
            row.classification = "ONE_SOURCE_IDENTITY_MATCHED";
            if (a) {
                row.coinmarketcap_price_usd = a->price_usd;
                row.coinmarketcap_market_cap_usd = a->market_cap_usd;
                row.coinmarketcap_volume_24h_usd = a->volume_24h_usd;
            }
            if (b) {
                row.coingecko_price_usd = b->price_usd;
                row.coingecko_market_cap_usd = b->market_cap_usd;
                row.coingecko_volume_24h_usd = b->volume_24h_usd;
            }
        }
        output.push_back(std::move(row));
    }
    return output;
}

inline std::vector<CrossProviderReference> compare_coingecko_coinpaprika_references(
    const ProviderSnapshot& gecko, const ProviderSnapshot& paprika,
    const std::vector<AssetIdentity>& identities = candidate_identity_seed()) {
    std::vector<CrossProviderReference> output;
    for (const auto& identity : identities) {
        CrossProviderReference row;
        row.canonical_asset_id = identity.canonical_asset_id;
        row.canonical_symbol = identity.canonical_symbol;
        const auto* a = find_by_provider_id(gecko, identity.coingecko_id);
        const auto* b = find_by_provider_id(paprika, identity.coinpaprika_id);
        if (a && b && a->symbol == identity.canonical_symbol && b->symbol == identity.canonical_symbol) {
            row.classification = "TWO_SOURCE_IDENTITY_MATCHED";
            row.coingecko_price_usd = a->price_usd;
            row.coinpaprika_price_usd = b->price_usd;
            const double midpoint = (a->price_usd + b->price_usd) / 2.0;
            row.price_difference_bps = midpoint > 0.0
                ? std::abs(a->price_usd - b->price_usd) / midpoint * 10000.0 : 0.0;
            row.coingecko_market_cap_usd = a->market_cap_usd;
            row.coinpaprika_market_cap_usd = b->market_cap_usd;
            row.coingecko_volume_24h_usd = a->volume_24h_usd;
            row.coinpaprika_volume_24h_usd = b->volume_24h_usd;
        } else if (a || b) {
            row.classification = "ONE_SOURCE_IDENTITY_MATCHED";
            if (a) {
                row.coingecko_price_usd = a->price_usd;
                row.coingecko_market_cap_usd = a->market_cap_usd;
                row.coingecko_volume_24h_usd = a->volume_24h_usd;
            }
            if (b) {
                row.coinpaprika_price_usd = b->price_usd;
                row.coinpaprika_market_cap_usd = b->market_cap_usd;
                row.coinpaprika_volume_24h_usd = b->volume_24h_usd;
            }
        }
        output.push_back(std::move(row));
    }
    return output;
}

inline std::vector<CrossProviderReference> compare_cmc_coinranking_references(
    const ProviderSnapshot& cmc, const ProviderSnapshot& ranking,
    const std::vector<AssetIdentity>& identities = candidate_identity_seed()) {
    std::vector<CrossProviderReference> output;
    for (const auto& identity : identities) {
        CrossProviderReference row;
        row.canonical_asset_id = identity.canonical_asset_id;
        row.canonical_symbol = identity.canonical_symbol;
        const auto* a = find_by_provider_id(cmc, identity.coinmarketcap_id);
        const auto* b = find_by_canonical_identity(ranking, identity);
        if (a && b && a->symbol == identity.canonical_symbol && b->symbol == identity.canonical_symbol) {
            row.classification = "TWO_SOURCE_IDENTITY_MATCHED";
            row.coinmarketcap_price_usd = a->price_usd;
            row.coinranking_price_usd = b->price_usd;
            const double midpoint = (a->price_usd + b->price_usd) / 2.0;
            row.price_difference_bps = midpoint > 0.0
                ? std::abs(a->price_usd - b->price_usd) / midpoint * 10000.0 : 0.0;
            row.coinmarketcap_market_cap_usd = a->market_cap_usd;
            row.coinranking_market_cap_usd = b->market_cap_usd;
            row.coinmarketcap_volume_24h_usd = a->volume_24h_usd;
            row.coinranking_volume_24h_usd = b->volume_24h_usd;
        } else if (a || b) {
            row.classification = "ONE_SOURCE_IDENTITY_MATCHED";
            if (a) {
                row.coinmarketcap_price_usd = a->price_usd;
                row.coinmarketcap_market_cap_usd = a->market_cap_usd;
                row.coinmarketcap_volume_24h_usd = a->volume_24h_usd;
            }
            if (b) {
                row.coinranking_price_usd = b->price_usd;
                row.coinranking_market_cap_usd = b->market_cap_usd;
                row.coinranking_volume_24h_usd = b->volume_24h_usd;
            }
        }
        output.push_back(std::move(row));
    }
    return output;
}

inline std::vector<CrossProviderReference> compare_cmc_coinpaprika_references(
    const ProviderSnapshot& cmc, const ProviderSnapshot& paprika,
    const std::vector<AssetIdentity>& identities = candidate_identity_seed()) {
    std::vector<CrossProviderReference> output;
    for (const auto& identity : identities) {
        CrossProviderReference row;
        row.canonical_asset_id = identity.canonical_asset_id;
        row.canonical_symbol = identity.canonical_symbol;
        const auto* a = find_by_provider_id(cmc, identity.coinmarketcap_id);
        const auto* b = find_by_provider_id(paprika, identity.coinpaprika_id);
        if (a && b && a->symbol == identity.canonical_symbol && b->symbol == identity.canonical_symbol) {
            row.classification = "TWO_SOURCE_IDENTITY_MATCHED";
            row.coinmarketcap_price_usd = a->price_usd;
            row.coinpaprika_price_usd = b->price_usd;
            const double midpoint = (a->price_usd + b->price_usd) / 2.0;
            row.price_difference_bps = midpoint > 0.0
                ? std::abs(a->price_usd - b->price_usd) / midpoint * 10000.0 : 0.0;
            row.coinmarketcap_market_cap_usd = a->market_cap_usd;
            row.coinpaprika_market_cap_usd = b->market_cap_usd;
            row.coinmarketcap_volume_24h_usd = a->volume_24h_usd;
            row.coinpaprika_volume_24h_usd = b->volume_24h_usd;
        } else if (a || b) {
            row.classification = "ONE_SOURCE_IDENTITY_MATCHED";
            if (a) {
                row.coinmarketcap_price_usd = a->price_usd;
                row.coinmarketcap_market_cap_usd = a->market_cap_usd;
                row.coinmarketcap_volume_24h_usd = a->volume_24h_usd;
            }
            if (b) {
                row.coinpaprika_price_usd = b->price_usd;
                row.coinpaprika_market_cap_usd = b->market_cap_usd;
                row.coinpaprika_volume_24h_usd = b->volume_24h_usd;
            }
        }
        output.push_back(std::move(row));
    }
    return output;
}

inline std::vector<CrossProviderReference> compare_coinranking_coinpaprika_references(
    const ProviderSnapshot& ranking, const ProviderSnapshot& paprika,
    const std::vector<AssetIdentity>& identities = candidate_identity_seed()) {
    std::vector<CrossProviderReference> output;
    for (const auto& identity : identities) {
        CrossProviderReference row;
        row.canonical_asset_id = identity.canonical_asset_id;
        row.canonical_symbol = identity.canonical_symbol;
        const auto* a = find_by_canonical_identity(ranking, identity);
        const auto* b = find_by_provider_id(paprika, identity.coinpaprika_id);
        if (a && b && a->symbol == identity.canonical_symbol && b->symbol == identity.canonical_symbol) {
            row.classification = "TWO_SOURCE_IDENTITY_MATCHED";
            row.coinranking_price_usd = a->price_usd;
            row.coinpaprika_price_usd = b->price_usd;
            const double midpoint = (a->price_usd + b->price_usd) / 2.0;
            row.price_difference_bps = midpoint > 0.0
                ? std::abs(a->price_usd - b->price_usd) / midpoint * 10000.0 : 0.0;
            row.coinranking_market_cap_usd = a->market_cap_usd;
            row.coinpaprika_market_cap_usd = b->market_cap_usd;
            row.coinranking_volume_24h_usd = a->volume_24h_usd;
            row.coinpaprika_volume_24h_usd = b->volume_24h_usd;
        } else if (a || b) {
            row.classification = "ONE_SOURCE_IDENTITY_MATCHED";
            if (a) {
                row.coinranking_price_usd = a->price_usd;
                row.coinranking_market_cap_usd = a->market_cap_usd;
                row.coinranking_volume_24h_usd = a->volume_24h_usd;
            }
            if (b) {
                row.coinpaprika_price_usd = b->price_usd;
                row.coinpaprika_market_cap_usd = b->market_cap_usd;
                row.coinpaprika_volume_24h_usd = b->volume_24h_usd;
            }
        }
        output.push_back(std::move(row));
    }
    return output;
}


inline json livecoinwatch_quota_budget() {
    constexpr std::int64_t daily_free_credits = 10000;
    constexpr std::int64_t assets_per_scan = 9;
    constexpr std::int64_t scans_per_day = 6;
    constexpr std::int64_t max_attempts_per_request = 2;
    const auto calls_per_day = assets_per_scan * scans_per_day;
    const auto worst_case = calls_per_day * max_attempts_per_request;
    return {
        {"daily_free_credits", daily_free_credits},
        {"expected_calls_per_day", calls_per_day},
        {"max_attempts_per_request", max_attempts_per_request},
        {"worst_case_daily_credits", worst_case},
        {"remaining_daily_headroom", daily_free_credits - worst_case},
        {"within_daily_free_quota", worst_case <= daily_free_credits}
    };
}

inline json snapshot_health_to_json(const ProviderSnapshot& snapshot) {
    return {
        {"provider_id", snapshot.provider_id},
        {"status", snapshot.status},
        {"license_status", snapshot.license_status},
        {"production_eligible", snapshot.production_eligible},
        {"regional_eligibility_status", snapshot.regional_eligibility_status},
        {"eligibility_scope", snapshot.eligibility_scope},
        {"retrieved_at_utc", snapshot.retrieved_at_utc},
        {"http_status", snapshot.http_status},
        {"error", snapshot.error},
        {"endpoint_used", snapshot.endpoint_used},
        {"freshness_status", snapshot.freshness_status},
        {"request_attempts", snapshot.request_attempts},
        {"quota_budget", snapshot.provider_id == "coinranking" ? coinranking_quota_budget() :
            (snapshot.provider_id == "cryptorank" ? cryptorank_quota_budget() :
            (snapshot.provider_id == "livecoinwatch" ? livecoinwatch_quota_budget() : json(nullptr)))},
        {"ticker_count", snapshot.tickers.size()}
    };
}

inline json snapshot_to_json(const ProviderSnapshot& snapshot) {
    json tickers = json::array();
    for (const auto& ticker : snapshot.tickers) {
        tickers.push_back({
            {"provider_id", ticker.provider_id}, {"provider_asset_id", ticker.provider_asset_id},
            {"symbol", ticker.symbol}, {"name", ticker.name},
            {"provider_timestamp_utc", ticker.provider_timestamp_utc},
            {"price_usd", ticker.price_usd}, {"market_cap_usd", ticker.market_cap_usd},
            {"volume_24h_usd", ticker.volume_24h_usd}, {"rank", ticker.rank}
        });
    }
    return {
        {"provider_id", snapshot.provider_id}, {"status", snapshot.status}, {"license_status", snapshot.license_status},
        {"retrieved_at_utc", snapshot.retrieved_at_utc}, {"http_status", snapshot.http_status},
        {"error", snapshot.error}, {"endpoint_used", snapshot.endpoint_used},
        {"freshness_status", snapshot.freshness_status},
        {"request_attempts", snapshot.request_attempts},
        {"quota_budget", snapshot.provider_id == "coinranking" ? coinranking_quota_budget() :
            (snapshot.provider_id == "cryptorank" ? cryptorank_quota_budget() : json(nullptr))},
        {"ticker_count", tickers.size()}, {"tickers", tickers}
    };
}

inline const MarketTicker* ticker_for_identity(
    const ProviderSnapshot& snapshot, const AssetIdentity& identity) {
    if (snapshot.provider_id == "coinmarketcap")
        return find_by_provider_id(snapshot, identity.coinmarketcap_id);
    if (snapshot.provider_id == "coinranking")
        return find_by_canonical_identity(snapshot, identity);
    if (snapshot.provider_id == "coinpaprika")
        return find_by_provider_id(snapshot, identity.coinpaprika_id);
    if (snapshot.provider_id == "coinmetrics_community") {
        std::string asset = identity.canonical_symbol;
        std::transform(asset.begin(), asset.end(), asset.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return find_by_provider_id(snapshot, asset);
    }
    if (snapshot.provider_id == "cryptorank")
        return find_cryptorank_ticker(snapshot, identity);
    return nullptr;
}

inline json build_spot_price_capability_routes(
    const std::vector<AssetIdentity>& identities,
    const std::vector<std::pair<const ProviderSnapshot*, bool>>& providers,
    std::int64_t max_age_ms = 15LL * 60LL * 1000LL) {
    ProviderCapabilityRegistry registry;
    json capabilities = json::array();

    for (const auto& provider : providers) {
        const auto& snapshot = *provider.first;
        std::vector<std::string> supported_assets;
        for (const auto& identity : identities) {
            const auto* ticker = ticker_for_identity(snapshot, identity);
            if (!ticker || ticker->symbol != identity.canonical_symbol ||
                !std::isfinite(ticker->price_usd) || ticker->price_usd <= 0.0) continue;
            const auto source_ms = parse_utc_iso_ms(ticker->provider_timestamp_utc);
            if (!source_ms) continue;
            const auto age_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count() - *source_ms;
            if (age_ms < 0 || age_ms > max_age_ms) continue;
            supported_assets.push_back(identity.canonical_symbol);
        }
        if (supported_assets.empty()) continue;

        const bool reachable = snapshot.status == "LIVE_RESPONSE_PARSED" &&
                               snapshot.freshness_status == "FRESH";
        const std::string license_status = provider.second
            ? "COMPATIBLE" : snapshot.license_status;
        const std::string runtime_status = reachable ? "REACHABLE" : "UNAVAILABLE";
        ProviderCapability capability{
            snapshot.provider_id, "price_usd", "SPOT_REFERENCE", "USD_PER_ASSET",
            "USD", supported_assets, max_age_ms, 0, license_status, runtime_status,
            provider.second, snapshot.regional_eligibility_status, snapshot.eligibility_scope
        };
        registry.add(capability);
        capabilities.push_back({
            {"provider_id", capability.provider_id},
            {"field", capability.field},
            {"market_scope", capability.market_scope},
            {"unit", capability.unit},
            {"quote_currency", capability.quote_currency},
            {"canonical_assets", capability.canonical_assets},
            {"max_age_ms", capability.max_age_ms},
            {"history_days", capability.history_days},
            {"license_status", capability.license_status},
            {"runtime_status", capability.runtime_status},
            {"production_eligible", capability.production_eligible},
            {"regional_eligibility_status", capability.regional_eligibility_status},
            {"eligibility_scope", capability.eligibility_scope}
        });
    }

    json routes = json::array();
    for (const auto& identity : identities) {
        const auto eligible = registry.eligible("price_usd", "SPOT_REFERENCE",
                                                identity.canonical_symbol);
        json provider_ids = json::array();
        for (const auto& capability : eligible)
            provider_ids.push_back(capability.provider_id);
        const std::string route_status = eligible.size() >= 2U ? "REAL_MULTI_SOURCE" :
            (eligible.size() == 1U ? "REAL_SINGLE_SOURCE" : "UNAVAILABLE");
        routes.push_back({
            {"canonical_asset_id", identity.canonical_asset_id},
            {"canonical_symbol", identity.canonical_symbol},
            {"field", "price_usd"},
            {"market_scope", "SPOT_REFERENCE"},
            {"unit", "USD_PER_ASSET"},
            {"quote_currency", "USD"},
            {"eligible_provider_count", eligible.size()},
            {"eligible_provider_ids", provider_ids},
            {"route_status", route_status},
            {"independence_basis", eligible.size() >= 2U
                ? "DISTINCT_PROVIDER_ORGANIZATIONS_AND_AGGREGATION_PIPELINES; UPSTREAM_EXCHANGE_OVERLAP_POSSIBLE"
                : "NOT_ESTABLISHED"}
        });
    }
    return {
        {"capabilities", capabilities},
        {"routes", routes}
    };
}

inline json collect_market_wide_provider_federation(
    bool frozen_production_universe, const json& provider_policy) {
    // Provider adapters are independently opt-in; disabled providers receive no HTTP request.
    auto cmc = provider_should_probe(provider_policy, "coinmarketcap")
        ? fetch_coinmarketcap() : disabled_provider_snapshot("coinmarketcap", provider_policy);
    auto gecko = fetch_coingecko(); // hard-disabled by published provider terms.
    auto ranking = provider_should_probe(provider_policy, "coinranking")
        ? fetch_coinranking() : disabled_provider_snapshot("coinranking", provider_policy);
    auto paprika = provider_should_probe(provider_policy, "coinpaprika")
        ? fetch_coinpaprika() : disabled_provider_snapshot("coinpaprika", provider_policy);
    auto cryptorank = provider_should_probe(provider_policy, "cryptorank")
        ? fetch_cryptorank() : disabled_provider_snapshot("cryptorank", provider_policy);
    auto coinmetrics = provider_should_probe(provider_policy, "coinmetrics_community")
        ? fetch_coinmetrics_community() : disabled_provider_snapshot("coinmetrics_community", provider_policy);
    const char* livecoinwatch_key_value = std::getenv("LIVECOINWATCH_API_KEY");
    const std::string livecoinwatch_key = livecoinwatch_key_value ? livecoinwatch_key_value : "";
    auto livecoinwatch = provider_should_probe(provider_policy, "livecoinwatch")
        ? fetch_livecoinwatch(livecoinwatch_key) : disabled_provider_snapshot("livecoinwatch", provider_policy);
    apply_provider_policy(cmc, provider_policy);
    apply_provider_policy(gecko, provider_policy);
    apply_provider_policy(ranking, provider_policy);
    apply_provider_policy(paprika, provider_policy);
    apply_provider_policy(cryptorank, provider_policy);
    apply_provider_policy(coinmetrics, provider_policy);
    apply_provider_policy(livecoinwatch, provider_policy);

    const auto& identities = candidate_identity_seed();
    const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    constexpr std::int64_t max_age_ms = 15LL * 60LL * 1000LL;
    evaluate_snapshot_freshness(cmc, identities, now_ms, max_age_ms);
    evaluate_snapshot_freshness(ranking, identities, now_ms, max_age_ms);
    evaluate_snapshot_freshness(paprika, identities, now_ms, max_age_ms);
    evaluate_snapshot_freshness(cryptorank, identities, now_ms, max_age_ms);
    evaluate_snapshot_freshness(coinmetrics, identities, now_ms, max_age_ms);
    evaluate_snapshot_freshness(livecoinwatch, identities, now_ms, max_age_ms);

    const bool cmc_eligible = cmc.production_eligible && cmc.freshness_status == "FRESH" &&
        cmc.license_status == "PERSONAL_FREE_BASIC_API_KEY";
    const bool ranking_eligible = ranking.production_eligible && ranking.freshness_status == "FRESH" &&
        ranking.license_status == "PERSONAL_INTERNAL_USE_FREE_PLAN";
    const bool paprika_eligible = paprika.production_eligible && paprika.freshness_status == "FRESH" &&
        paprika.license_status == "PERSONAL_USE_ONLY";
    const bool cryptorank_eligible = cryptorank.production_eligible &&
        cryptorank.freshness_status == "FRESH" &&
        cryptorank.license_status == "CC_BY_NC_SA_4_0_NONCOMMERCIAL";
    const bool coinmetrics_eligible = coinmetrics.production_eligible &&
        coinmetrics.freshness_status == "FRESH" &&
        coinmetrics.license_status == "CC_BY_NC_4_0_NONCOMMERCIAL";
    const bool livecoinwatch_eligible = livecoinwatch.production_eligible &&
        livecoinwatch.freshness_status == "FRESH" &&
        livecoinwatch.license_status == "API_ATTRIBUTION_REQUIRED";
    const std::vector<std::pair<const ProviderSnapshot*, bool>> providers{
        {&cmc, cmc_eligible}, {&gecko, false}, {&ranking, ranking_eligible},
        {&paprika, paprika_eligible}, {&cryptorank, cryptorank_eligible},
        {&coinmetrics, coinmetrics_eligible}, {&livecoinwatch, livecoinwatch_eligible}
    };
    const auto spot_price_routing = build_spot_price_capability_routes(identities, providers);

    json candidate_rows = json::array();
    bool btc_two_source_match = false;
    std::size_t matched_asset_count = 0U;
    for (const auto& identity : identities) {
        std::vector<std::pair<std::string, const MarketTicker*>> valid_quotes;
        for (const auto& provider : providers) {
            if (!provider.second) continue;
            const auto* ticker = ticker_for_identity(*provider.first, identity);
            if (!ticker || ticker->symbol != identity.canonical_symbol ||
                !std::isfinite(ticker->price_usd) || ticker->price_usd <= 0.0) continue;
            const auto source_ms = parse_utc_iso_ms(ticker->provider_timestamp_utc);
            if (!source_ms) continue;
            const auto age_ms = now_ms - *source_ms;
            if (age_ms < -300'000LL || age_ms > max_age_ms) continue;
            valid_quotes.emplace_back(provider.first->provider_id, ticker);
        }

        std::string classification = "UNAVAILABLE";
        std::string pair = "NONE";
        double price_difference_bps = 0.0;
        if (valid_quotes.size() >= 2U) {
            classification = "TWO_SOURCE_IDENTITY_MATCHED";
            double best_difference = std::numeric_limits<double>::max();
            for (std::size_t left = 0; left < valid_quotes.size(); ++left) {
                for (std::size_t right = left + 1; right < valid_quotes.size(); ++right) {
                    const double a = valid_quotes[left].second->price_usd;
                    const double b = valid_quotes[right].second->price_usd;
                    const double midpoint = (a + b) / 2.0;
                    if (midpoint <= 0.0) continue;
                    const double difference = std::abs(a - b) / midpoint * 10000.0;
                    if (difference < best_difference) {
                        best_difference = difference;
                        price_difference_bps = difference;
                        pair = valid_quotes[left].first + "+" + valid_quotes[right].first;
                    }
                }
            }
            ++matched_asset_count;
        } else if (valid_quotes.size() == 1U) {
            classification = "ONE_SOURCE_IDENTITY_MATCHED";
        }
        if (identity.canonical_symbol == "BTC" &&
            classification == "TWO_SOURCE_IDENTITY_MATCHED") btc_two_source_match = true;
        const bool two_source_match = classification == "TWO_SOURCE_IDENTITY_MATCHED";
        const bool deviation_reportable = two_source_match;
        const std::string deviation_status = !two_source_match
            ? "UNAVAILABLE" : "OBSERVED_NOT_CALIBRATED";
        candidate_rows.push_back({
            {"canonical_asset_id", identity.canonical_asset_id},
            {"canonical_symbol", identity.canonical_symbol},
            {"classification", classification},
            {"matched_provider_pair", pair},
            {"price_difference_bps", deviation_reportable
                ? json(price_difference_bps) : json(nullptr)},
            {"price_deviation_status", deviation_status}
        });
    }

    const int live_provider_count = static_cast<int>(std::count_if(
        providers.begin(), providers.end(), [](const auto& item) {
            return item.first->status == "LIVE_RESPONSE_PARSED";
        }));
    const int eligible_fresh_provider_count = static_cast<int>(std::count_if(
        providers.begin(), providers.end(), [](const auto& item) { return item.second; }));
    const auto matched_price_route_count = static_cast<std::size_t>(std::count_if(
        spot_price_routing.at("routes").begin(), spot_price_routing.at("routes").end(),
        [](const json& route) {
            return route.value("route_status", std::string{}) == "REAL_MULTI_SOURCE";
        }));
    const bool pass = frozen_production_universe && eligible_fresh_provider_count >= 2 &&
        btc_two_source_match && matched_asset_count == identities.size() &&
        matched_price_route_count == identities.size();

    json provider_health = json::array();
    for (const auto& provider : providers)
        provider_health.push_back(snapshot_health_to_json(*provider.first));

    return {
        {"schema_version", "1.0.0"},
        {"status", pass
            ? "TWO_FRESH_LICENSE_ELIGIBLE_PROVIDERS_FULL_NINE_ASSET_MATCH"
            : "PROVIDER_DISCOVERY_PARTIAL"},
        {"generated_at_utc", utc_now_iso()},
        {"production_universe_status", frozen_production_universe
            ? "PRODUCTION_UNIVERSE_FROZEN" : "DISCOVERY_ONLY_NOT_FROZEN"},
        {"live_provider_count", live_provider_count},
        {"production_eligible_fresh_provider_count", eligible_fresh_provider_count},
        {"matched_asset_count", matched_asset_count},
        {"matched_price_route_count", matched_price_route_count},
        {"required_asset_count", identities.size()},
        {"providers", provider_health},
        {"candidate_seed", candidate_rows},
        {"capability_registry", spot_price_routing.at("capabilities")},
        {"field_routes", spot_price_routing.at("routes")},
        {"attribution", "Market-wide reference diagnostics: CoinPaprika and Coinranking. Coinranking attribution is required; raw Coinranking data is not redistributed. CoinPaprika attribution is required. Coin Metrics Community remains research-only and is not counted in production routes."},
        {"limitations", json::array({
            "CoinGecko is disabled under its published excluded-country terms; HTTP reachability does not override contractual eligibility.",
            "CoinMarketCap remains disabled; its API-key presence does not resolve OFAC-related prohibited-use language or target-jurisdiction applicability. No CMC request is issued.",
            "Coinranking is queried in diagnostic-only mode until its fresh 9-asset coverage, identity and cross-provider price-agreement checks are reviewed; diagnostic data is not counted as a production route.",
            "Coinranking private internal use only; attribution is required and raw data resale or redistribution is not permitted under the reviewed API terms.",
            "CoinPaprika free API is personal-use only; no raw ticker payload is redistributed.",
            "Coin Metrics Community ReferenceRateUSD is probed as a research-only second-source candidate; CC BY-NC 4.0 attribution is required and production eligibility remains false until target-jurisdiction terms, nine-asset coverage and <=15-minute freshness are verified.",
            "DefiLlama is disabled because the /prices/current endpoint does not disclose per-asset upstream provenance; the separate TVL methodology statement does not establish this endpoint's source.",
            "CryptoRank Sandbox is CC BY-NC-SA, requires an API key, and is limited to non-commercial use with attribution and share-alike obligations; it is not production-eligible until account, jurisdiction and downstream-use checks pass.",
            "Provider account and target-user jurisdiction eligibility are explicit production gates; backend HTTP reachability is not eligibility.",
            "Raw provider ticker payloads and absolute market metrics are not emitted to public workflow artifacts.",
            "Market-wide spot references are not perpetual contract prices.",
            "This reference federation does not provide futures OHLCV, funding, open interest or order-book depth.",
            "The configured nine-asset universe is frozen separately; provider-to-asset identity matches remain provisional until two eligible providers independently confirm every asset.",
            "Provider overlap by itself is not evidence of executable liquidity or a trading edge."
        })}
    };
}

} // namespace cfss::federation

// V21.1 live validation checkpoint: schema and canonical routes.
