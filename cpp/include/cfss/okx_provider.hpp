#pragma once
#include "cfss/hash.hpp"
#include "cfss/atomic_file.hpp"
#include "cfss/kucoin_provider.hpp"
#include "cfss/provider_resilience.hpp"
#include "cfss/provider_federation.hpp"
#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <limits>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <filesystem>
#include <functional>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <utility>

namespace cfss::okx {
using json = nlohmann::json;

// شناسهٔ هر اجرای اسکن باید مستقل باشد؛ بازهٔ کندل و فهرست نمادها به‌تنهایی کافی نیستند.
inline std::string make_scan_id(
    const std::string& scan_material,
    const std::string& run_id,
    const std::string& workflow_run_id = {},
    const std::string& workflow_run_attempt = {}) {
    if (run_id.empty()) {
        throw std::invalid_argument("scan_identity_run_id_missing");
    }
    std::string identity = scan_material + "\nrun_id=" + run_id;
    if (!workflow_run_id.empty()) identity += "\ngithub_run_id=" + workflow_run_id;
    if (!workflow_run_attempt.empty()) identity += "\ngithub_run_attempt=" + workflow_run_attempt;
    return "scan-" + cfss::sha256_hex(identity);
}

inline std::atomic<std::uint64_t>& http_request_attempts() { static std::atomic<std::uint64_t> value{0}; return value; }
inline std::atomic<std::uint64_t>& http_failed_attempts() { static std::atomic<std::uint64_t> value{0}; return value; }
inline std::atomic<std::uint64_t>& http_retry_attempts() { static std::atomic<std::uint64_t> value{0}; return value; }
inline std::atomic<std::uint64_t>& exhausted_requests() { static std::atomic<std::uint64_t> value{0}; return value; }
inline json request_metrics() {
    return {{"http_request_attempts", http_request_attempts().load()},
            {"http_failed_attempts", http_failed_attempts().load()},
            {"http_retry_attempts", http_retry_attempts().load()},
            {"exhausted_requests", exhausted_requests().load()}};
}

inline std::size_t write_body(char* data, std::size_t size, std::size_t count, void* ctx) {
    if (!ctx || (size != 0U && count > static_cast<std::size_t>(-1) / size)) return 0U;
    const auto bytes = size * count;
    static_cast<std::string*>(ctx)->append(data, bytes);
    return bytes;
}

struct HttpResponse { long status{0}; CURLcode transport{CURLE_FAILED_INIT}; std::string body; };

inline HttpResponse get(const std::string& url, long timeout_seconds = 25L) {
    HttpResponse out;
    CURL* curl = curl_easy_init();
    if (!curl) throw std::runtime_error("curl_init_failed");
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_body);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &out.body);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeout_seconds);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "CFSS-CXX20/1.0");
    http_request_attempts().fetch_add(1U);
    out.transport = curl_easy_perform(curl);
    if (out.transport == CURLE_OK) curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &out.status);
    if (out.transport != CURLE_OK || out.status < 200 || out.status >= 400)
        http_failed_attempts().fetch_add(1U);
    curl_easy_cleanup(curl);
    return out;
}

inline std::string encode(const std::string& value) {
    CURL* curl = curl_easy_init();
    if (!curl) throw std::runtime_error("curl_url_encoder_init_failed");
    char* raw = curl_easy_escape(curl, value.c_str(), static_cast<int>(value.size()));
    if (!raw) { curl_easy_cleanup(curl); throw std::runtime_error("curl_url_encode_failed"); }
    std::string result{raw};
    curl_free(raw);
    curl_easy_cleanup(curl);
    return result;
}

inline bool retryable_http_failure(CURLcode transport, long status) {
    return transport != CURLE_OK || status == 408L || status == 429L ||
        (status >= 500L && status <= 599L);
}

inline bool retryable_okx_error_code(const std::string& code) {
    return code == "50011" || code == "50013";
}

inline std::chrono::milliseconds retry_delay(const std::string& url, int attempt) {
    const auto exponent = std::min(attempt, 4);
    const auto base_ms = std::min(8000, 500 * (1 << exponent));
    const auto jitter_seed = std::hash<std::string>{}(url + ":" + std::to_string(attempt));
    const auto jitter_ms = static_cast<int>(jitter_seed % 251U);
    return std::chrono::milliseconds(base_ms + jitter_ms);
}

inline json request(const std::string& path, int attempts = 3) {
    auto& breaker = cfss::resilience::okx_circuit_breaker();
    if (!breaker.allow_request()) throw std::runtime_error("okx_circuit_open");
    const std::string url = "https://www.okx.com" + path;
    std::string last_error = "provider_request_failed";
    for (int attempt = 0; attempt < attempts; ++attempt) {
        if (attempt > 0) http_retry_attempts().fetch_add(1U);
        HttpResponse response;
        try {
            response = get(url);
        } catch (const std::exception& e) {
            last_error = std::string{"okx_transport_exception:"} + e.what();
            if (attempt + 1 < attempts) {
                std::this_thread::sleep_for(retry_delay(url, attempt));
                continue;
            }
            break;
        }
        bool retryable = false;
        if (response.transport == CURLE_OK && response.status == 200) {
            json parsed;
            try {
                parsed = json::parse(response.body);
            } catch (const std::exception& e) {
                last_error = std::string{"json_parse_failed:"} + e.what();
                break;
            }
            const auto code = parsed.value("code", std::string{"missing_code"});
            if (code == "0" && parsed.contains("data") && parsed["data"].is_array()) {
                breaker.record_success();
                return parsed;
            }
            last_error = "okx_api_error:" + code + ":" + parsed.value("msg", std::string{});
            retryable = retryable_okx_error_code(code);
        } else {
            last_error = "http_or_transport_error:" + std::to_string(response.status) + ":" +
                         curl_easy_strerror(response.transport);
            retryable = retryable_http_failure(response.transport, response.status);
        }
        if (!retryable || attempt + 1 >= attempts) break;
        std::this_thread::sleep_for(retry_delay(url, attempt));
    }
    breaker.record_failure();
    exhausted_requests().fetch_add(1U);
    throw std::runtime_error(last_error);
}
inline std::int64_t now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

inline std::string uppercase_symbol(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
    return value;
}

inline bool valid_crypto_symbol(const std::string& symbol) {
    return !symbol.empty() && symbol.size() <= 20U &&
        std::all_of(symbol.begin(), symbol.end(), [](unsigned char ch) {
            return (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9');
        });
}

inline bool is_known_non_crypto_underlying(const std::string& raw_symbol) {
    static const std::set<std::string> blocked{
        "SOXL", "SNDK", "NVDA", "ANTHROPIC", "XAU", "XAG", "GOLD", "SILVER",
        "TSLA", "AAPL", "MSFT", "META", "AMZN", "GOOGL", "GOOG", "NFLX",
        "MSTR", "COIN", "SPY", "QQQ", "USO", "UNG", "TLT", "GDX", "SMH",
        "NVDL", "NVDX", "TSLL", "TSLT", "AAPU", "AMZU", "MSFU", "METU",
        "PLTR", "AMD", "INTC", "AVGO", "ORCL", "CRM", "CRWD", "SMCI", "ARM",
        "BABA", "PDD", "JD", "NIO", "XOM", "CVX", "BAC", "JPM", "GS", "WFC",
        "DIS", "UBER", "ABNB", "PYPL", "HOOD", "VIX", "DXY", "WTI", "BRENT"
    };
    return blocked.contains(uppercase_symbol(raw_symbol));
}

struct CryptoUniverse {
    std::set<std::string> symbols;
    json artifact;
};

inline CryptoUniverse load_crypto_universe(
    const std::set<std::string>& required_symbols,
    const std::string& manifest_sha256,
    const std::string& canonical_id_namespace,
    const json& canonical_assets,
    const json& selection_freeze) {
    const auto retrieved_at = now_ms();
    if (required_symbols.size() != 9U || !required_symbols.contains("BTC"))
        throw std::invalid_argument("owner_universe_manifest_must_contain_exactly_nine_assets_including_btc");
    if (manifest_sha256.size() != 64U ||
        !std::all_of(manifest_sha256.begin(), manifest_sha256.end(),
                     [](unsigned char ch) { return std::isxdigit(ch) != 0; }))
        throw std::invalid_argument("owner_universe_manifest_sha256_invalid");
    if (canonical_id_namespace != "cfss:asset" || !canonical_assets.is_array() ||
        canonical_assets.size() != 9U || !selection_freeze.is_object() ||
        selection_freeze.value("status", std::string{}) != "NOT_VERIFIED")
        throw std::invalid_argument("owner_universe_canonical_metadata_invalid");

    json symbol_array = json::array();
    std::string hash_material;
    for (const auto& raw_symbol : required_symbols) {
        const auto symbol = uppercase_symbol(raw_symbol);
        if (!valid_crypto_symbol(symbol) || is_known_non_crypto_underlying(symbol))
            throw std::invalid_argument("owner_universe_manifest_symbol_invalid:" + symbol);
        symbol_array.push_back(symbol);
        hash_material += symbol + "\n";
    }

    json artifact{
        {"schema_version", "1.0.0"},
        {"artifact_type", "cfss_crypto_universe_v1"},
        {"status", "OWNER_MANIFEST_VERIFIED"},
        {"provider_id", "owner_manifest"},
        {"source_endpoint", "config/universe.json"},
        {"attribution", "Owner-configured V21.1 production universe"},
        {"freshness_status", "OWNER_CONFIG"},
        {"manifest_loaded_at_ms", retrieved_at},
        {"manifest_path", "config/universe.json"},
        {"manifest_sha256", manifest_sha256},
        {"selection_freeze_status", "NOT_VERIFIED"},
        {"canonical_id_namespace", canonical_id_namespace},
        {"assets", canonical_assets},
        {"selection_freeze", selection_freeze},
        {"symbol_count", required_symbols.size()},
        {"symbols_sha256", cfss::sha256_hex(hash_material)},
        {"symbols", symbol_array}
    };
    return {required_symbols, std::move(artifact)};
}

inline bool is_verified_crypto_underlying(const std::string& raw_symbol,
                                          const std::set<std::string>& crypto_symbols) {
    const auto symbol = uppercase_symbol(raw_symbol);
    return !symbol.empty() && crypto_symbols.contains(symbol) &&
           !is_known_non_crypto_underlying(symbol);
}
inline std::string utc_iso(std::int64_t epoch_ms) {
    const auto seconds = static_cast<std::time_t>(epoch_ms / 1000);
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &seconds);
#else
    gmtime_r(&seconds, &tm);
#endif
    char buffer[32]{};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buffer;
}
inline std::optional<double> number(const json& value) {
    if (value.is_number()) {
        const double n = value.get<double>();
        if (std::isfinite(n)) return n;
    }
    if (value.is_string()) {
        try {
            const double n = std::stod(value.get<std::string>());
            if (std::isfinite(n)) return n;
        } catch (...) {}
    }
    return std::nullopt;
}
inline std::optional<std::int64_t> parse_iso_utc_ms(const std::string& value) {
    if (value.size() < 19U) return std::nullopt;
    std::tm parsed{};
    std::istringstream input(value.substr(0U, 19U));
    input >> std::get_time(&parsed, "%Y-%m-%dT%H:%M:%S");
    if (input.fail()) return std::nullopt;
    const auto seconds = timegm(&parsed);
    if (seconds < 0) return std::nullopt;
    return static_cast<std::int64_t>(seconds) * 1000LL;
}

inline json fetch_market_reference(const json& canonical_assets, const json& provider_registry = json::object()) {
    const auto retrieved_at = now_ms();
    json coinpaprika_rows = json::array();
    json okx_rows = json::array();
    json coinmetrics_rows = json::array();
    json coinpaprika_provider{
        {"provider_id", "coinpaprika"},
        {"source_class", "NON_EXCHANGE_MARKET_WIDE_AGGREGATOR"},
        {"endpoint", "https://api.coinpaprika.com/v1/tickers"},
        {"access_tier", "FREE_PERSONAL_ONLY"},
        {"authentication_required", false},
        {"account_required", false},
        {"license_status", "OWNER_REVIEW_REQUIRED_PERSONAL_USE_ONLY"},
        {"geography_status", "NOT_VERIFIED"},
        {"attribution_required", true},
        {"production_eligible", false},
        {"calls_per_run", 1},
        {"monthly_call_limit", 20000},
        {"max_update_interval_seconds", 600},
        {"terms_eligibility", "NOT_VERIFIED"},
        {"iran_eligibility", "NOT_VERIFIED"},
        {"attribution_status", "NOT_VERIFIED"},
        {"raw_data_redistribution", "NOT_ALLOWED"},
        {"retrieved_at_ms", retrieved_at},
        {"http_status", nullptr},
        {"transport_status", "NOT_TESTED"},
        {"status", "UNAVAILABLE"}
    };
    json okx_provider{
        {"provider_id", "okx_index"},
        {"source_class", "EXCHANGE_PUBLISHED_COMPOSITE_INDEX"},
        {"endpoint", "https://www.okx.com/api/v5/market/index-tickers?quoteCcy=USDT"},
        {"authentication_required", false},
        {"license_status", "NOT_VERIFIED"},
        {"geography_status", "GITHUB_RUNNER_ONLY_IRAN_NOT_TESTED"},
        {"retrieved_at_ms", retrieved_at},
        {"http_status", nullptr},
        {"transport_status", "NOT_TESTED"},
        {"status", "UNAVAILABLE"}
    };
    json coinmetrics_provider{
        {"provider_id", "coinmetrics_community"},
        {"source_class", "NON_EXCHANGE_MARKET_WIDE_REFERENCE_RATE"},
        {"endpoint", "https://community-api.coinmetrics.io/v4/timeseries/asset-metrics"},
        {"access_tier", "COMMUNITY_FREE_NONCOMMERCIAL"},
        {"authentication_required", false},
        {"account_required", false},
        {"rate_limit", "10 requests per 6 seconds per IP"},
        {"reference_metric", "ReferenceRateUSD"},
        {"reference_frequency", "1m"},
        {"license_status", "OWNER_CONFIRMATION_REQUIRED_CC_BY_NC_4_0"},
        {"geography_status", "NOT_VERIFIED"},
        {"attribution_required", true},
        {"underlying_constituent_overlap_status", "NOT_VERIFIED"},
        {"production_eligible", false},
        {"retrieved_at_ms", retrieved_at},
        {"http_status", nullptr},
        {"transport_status", "NOT_TESTED"},
        {"status", "UNAVAILABLE"}
    };

    for (const auto& asset : canonical_assets) {
        coinpaprika_rows.push_back({
            {"canonical_id", asset.value("canonical_id", std::string{})},
            {"symbol", asset.value("symbol", std::string{})},
            {"provider_id", "coinpaprika"},
            {"provider_asset_id", nullptr}, {"source_timestamp", nullptr},
            {"source_timestamp_ms", nullptr}, {"retrieved_at_ms", retrieved_at},
            {"source_age_ms", nullptr}, {"price_usd", nullptr},
            {"spot_volume_24h_usd", nullptr}, {"market_cap_usd", nullptr},
            {"freshness_status", "UNAVAILABLE"}, {"data_quality", "UNAVAILABLE"},
            {"mapping_status", "NOT_TESTED"}, {"market_scope", "MARKET_WIDE_SPOT_AGGREGATE"},
            {"field", "price_usd"}, {"unit", "USD"}, {"quote_currency", "USD"},
            {"methodology_id", "coinpaprika_ticker_spot_aggregate_v1"},
            {"quality_status", "UNAVAILABLE"}, {"data_class", "UNAVAILABLE"},
            {"license_status", "OWNER_REVIEW_REQUIRED_PERSONAL_USE_ONLY"}, {"geography_status", "NOT_VERIFIED"}
        });
    }
    for (const auto& asset : canonical_assets) {
        coinmetrics_rows.push_back({
            {"canonical_id", asset.value("canonical_id", std::string{})},
            {"symbol", asset.value("symbol", std::string{})},
            {"provider_id", "coinmetrics_community"},
            {"provider_asset_id", nullptr},
            {"source_timestamp", nullptr},
            {"source_timestamp_ms", nullptr},
            {"retrieved_at_ms", retrieved_at},
            {"source_age_ms", nullptr},
            {"price_usd", nullptr},
            {"freshness_status", "UNAVAILABLE"},
            {"data_quality", "UNAVAILABLE"},
            {"mapping_status", "NOT_TESTED"},
            {"market_scope", "MARKET_WIDE_REFERENCE_RATE"},
            {"field", "price_usd"}, {"unit", "USD"}, {"quote_currency", "USD"},
            {"quality_status", "UNAVAILABLE"}, {"data_class", "UNAVAILABLE"},
            {"methodology_id", "coinmetrics_reference_rate_1m_v1"},
            {"interval", "1m"},
            {"license_status", "OWNER_CONFIRMATION_REQUIRED_CC_BY_NC_4_0"},
            {"geography_status", "NOT_VERIFIED"}
        });
    }
    coinmetrics_provider["asset_count"] = canonical_assets.size();
    coinmetrics_provider["asset_count"] = canonical_assets.size();
    coinmetrics_provider["valid_asset_count"] = 0;
    coinmetrics_provider["fresh_asset_count"] = 0;

    coinpaprika_provider["asset_count"] = canonical_assets.size();
    coinpaprika_provider["valid_asset_count"] = 0;
    coinpaprika_provider["fresh_asset_count"] = 0;
    try {
        const auto response = get("https://api.coinpaprika.com/v1/tickers");
        coinpaprika_provider["http_status"] = response.status;
        coinpaprika_provider["transport_status"] =
            response.transport == CURLE_OK ? "OK" : curl_easy_strerror(response.transport);
        if (response.transport == CURLE_OK && response.status == 200L) {
            const auto parsed = json::parse(response.body);
            if (parsed.is_array()) {
                std::size_t valid_count = 0U;
                std::size_t fresh_count = 0U;
                std::size_t asset_index = 0U;
                for (const auto& asset : canonical_assets) {
                    const auto base = asset.value("base_symbol", std::string{});
                    const auto name = asset.value("canonical_name", std::string{});
                    std::vector<json> matches;
                    for (const auto& row : parsed) {
                        if (row.is_object() &&
                            row.value("symbol", std::string{}) == base &&
                            row.value("name", std::string{}) == name)
                            matches.push_back(row);
                    }
                    json record{
                        {"canonical_id", asset.value("canonical_id", std::string{})},
                        {"symbol", asset.value("symbol", std::string{})},
                        {"provider_id", "coinpaprika"},
                        {"provider_asset_id", nullptr},
                        {"source_timestamp", nullptr},
                        {"source_timestamp_ms", nullptr},
                        {"retrieved_at_ms", retrieved_at},
                        {"source_age_ms", nullptr},
                        {"price_usd", nullptr},
                        {"spot_volume_24h_usd", nullptr},
                        {"market_cap_usd", nullptr},
                        {"freshness_status", "UNAVAILABLE"},
                        {"data_quality", "UNAVAILABLE"},
                        {"mapping_status", matches.empty() ? "NOT_FOUND" : (matches.size() == 1U ? "MATCHED" : "AMBIGUOUS")},
                        {"market_scope", "MARKET_WIDE_SPOT_AGGREGATE"}, {"field", "price_usd"},
                        {"unit", "USD"}, {"quote_currency", "USD"},
                        {"methodology_id", "coinpaprika_ticker_spot_aggregate_v1"},
                        {"quality_status", "UNAVAILABLE"}, {"data_class", "UNAVAILABLE"},
                        {"license_status", "OWNER_REVIEW_REQUIRED_PERSONAL_USE_ONLY"}, {"geography_status", "NOT_VERIFIED"}
                    };
                    if (matches.size() == 1U) {
                        const auto& row = matches.front();
                        const auto source_timestamp = row.value("last_updated", std::string{});
                        const auto source_ms = parse_iso_utc_ms(source_timestamp);
                        const auto usd = row.value("quotes", json::object()).value("USD", json::object());
                        const auto price = number(usd.value("price", json{}));
                        const auto volume = number(usd.value("volume_24h", json{}));
                        const auto market_cap = number(usd.value("market_cap", json{}));
                        record["provider_asset_id"] = row.value("id", std::string{});
                        record["source_timestamp"] = source_timestamp;
                        if (source_ms) {
                            const auto age = retrieved_at - *source_ms;
                            record["source_timestamp_ms"] = *source_ms;
                            record["source_age_ms"] = age;
                            record["freshness_status"] =
                                (age >= 0 && age <= 600000LL) ? "LIVE" : "STALE";
                        } else {
                            record["freshness_status"] = "INVALID_TIMESTAMP";
                        }
                        if (price && *price > 0.0 && volume && *volume >= 0.0 &&
                            market_cap && *market_cap >= 0.0 && source_ms) {
                            record["price_usd"] = *price;
                            record["spot_volume_24h_usd"] = *volume;
                            record["market_cap_usd"] = *market_cap;
                            record["data_quality"] = "REAL";
                            record["quality_status"] = "REAL_SINGLE_SOURCE";
                            record["data_class"] = "REAL";
                            ++valid_count;
                            if (record["freshness_status"] == "LIVE") ++fresh_count;
                        }
                    }
                    coinpaprika_rows[asset_index++] = std::move(record);
                }
                coinpaprika_provider["asset_count"] = coinpaprika_rows.size();
                coinpaprika_provider["valid_asset_count"] = valid_count;
                coinpaprika_provider["fresh_asset_count"] = fresh_count;
                coinpaprika_provider["status"] =
                    (valid_count == canonical_assets.size() && fresh_count == canonical_assets.size())
                        ? "LIVE" : "DEGRADED";
            }
        }
    } catch (const std::exception&) {
        coinpaprika_provider["error_code"] = "COINPAPRIKA_FETCH_FAILED";
    }

    // Coin Metrics Community is an optional non-exchange reference-price cross-check.
    // Its CC BY-NC 4.0 terms require owner confirmation; it is never promoted to production here.
    try {
        const std::string endpoint =
            "https://community-api.coinmetrics.io/v4/timeseries/asset-metrics?assets=btc,eth,sol,bnb,xrp,doge,ada,link,avax&metrics=ReferenceRateUSD&frequency=1m&limit_per_asset=1";
        const auto response = get(endpoint);
        coinmetrics_provider["http_status"] = response.status;
        coinmetrics_provider["transport_status"] =
            response.transport == CURLE_OK ? "OK" : curl_easy_strerror(response.transport);
        if (response.transport == CURLE_OK && response.status == 200L) {
            const auto parsed = json::parse(response.body);
            if (parsed.is_object() && parsed.contains("data") && parsed.at("data").is_array()) {
                std::size_t valid_count = 0U;
                std::size_t fresh_count = 0U;
                std::size_t asset_index = 0U;
                for (const auto& asset : canonical_assets) {
                    auto base = asset.value("base_symbol", std::string{});
                    std::transform(base.begin(), base.end(), base.begin(),
                        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    std::vector<json> matches;
                    for (const auto& row : parsed.at("data")) {
                        if (row.is_object() && row.value("asset", std::string{}) == base)
                            matches.push_back(row);
                    }
                    json record{
                        {"canonical_id", asset.value("canonical_id", std::string{})},
                        {"symbol", asset.value("symbol", std::string{})},
                        {"provider_id", "coinmetrics_community"},
                        {"provider_asset_id", base},
                        {"source_timestamp", nullptr},
                        {"source_timestamp_ms", nullptr},
                        {"retrieved_at_ms", retrieved_at},
                        {"source_age_ms", nullptr},
                        {"price_usd", nullptr},
                        {"freshness_status", "UNAVAILABLE"},
                        {"data_quality", "UNAVAILABLE"},
                        {"mapping_status", matches.empty() ? "NOT_FOUND" :
                            (matches.size() == 1U ? "MATCHED" : "AMBIGUOUS")},
                        {"market_scope", "MARKET_WIDE_REFERENCE_RATE"},
                        {"field", "price_usd"}, {"unit", "USD"}, {"quote_currency", "USD"},
                        {"quality_status", "UNAVAILABLE"}, {"data_class", "UNAVAILABLE"},
                        {"methodology_id", "coinmetrics_reference_rate_1m_v1"},
                        {"interval", "1m"},
                        {"license_status", "OWNER_CONFIRMATION_REQUIRED_CC_BY_NC_4_0"},
                        {"geography_status", "NOT_VERIFIED"}
                    };
                    if (matches.size() == 1U) {
                        const auto& row = matches.front();
                        const auto source_timestamp = row.value("time", std::string{});
                        const auto source_ms = parse_iso_utc_ms(source_timestamp);
                        const auto price = number(row.value("ReferenceRateUSD", json{}));
                        record["source_timestamp"] = source_timestamp;
                        if (source_ms) {
                            const auto age = retrieved_at - *source_ms;
                            record["source_timestamp_ms"] = *source_ms;
                            record["source_age_ms"] = age;
                            record["freshness_status"] =
                                (age >= 0 && age <= 180000LL) ? "LIVE" :
                                (age < 0 ? "FUTURE_TIMESTAMP" : "STALE");
                        } else {
                            record["freshness_status"] = "INVALID_TIMESTAMP";
                        }
                        if (price && *price > 0.0 && source_ms) {
                            record["price_usd"] = *price;
                            record["data_quality"] = "REAL";
                            record["quality_status"] = "REAL_SINGLE_SOURCE";
                            record["data_class"] = "REAL";
                            ++valid_count;
                            if (record["freshness_status"] == "LIVE") ++fresh_count;
                        }
                    }
                    coinmetrics_rows[asset_index++] = std::move(record);
                }
                coinmetrics_provider["valid_asset_count"] = valid_count;
                coinmetrics_provider["fresh_asset_count"] = fresh_count;
                coinmetrics_provider["status"] =
                    (valid_count == canonical_assets.size() && fresh_count == canonical_assets.size())
                        ? "LIVE" : "DEGRADED";
            } else {
                coinmetrics_provider["error_code"] = "COINMETRICS_SCHEMA_INVALID";
            }
        } else {
            coinmetrics_provider["error_code"] = "COINMETRICS_HTTP_OR_TRANSPORT_FAILURE";
        }
    } catch (const std::exception&) {
        coinmetrics_provider["error_code"] = "COINMETRICS_FETCH_FAILED";
    }

    for (const auto& asset : canonical_assets) {
        const auto base = asset.value("base_symbol", std::string{});
        okx_rows.push_back({
            {"canonical_id", asset.value("canonical_id", std::string{})},
            {"symbol", asset.value("symbol", std::string{})},
            {"provider_id", "okx_index"}, {"provider_asset_id", base + "-USDT"},
            {"source_timestamp_ms", nullptr}, {"retrieved_at_ms", retrieved_at},
            {"source_age_ms", nullptr}, {"price_usd", nullptr},
            {"freshness_status", "UNAVAILABLE"}, {"data_quality", "UNAVAILABLE"},
            {"market_scope", "EXCHANGE_INDEX"}, {"field", "price_usd"},
            {"unit", "USD"}, {"quote_currency", "USDT"},
            {"methodology_id", "okx_published_index_v1"},
            {"quality_status", "UNAVAILABLE"}, {"data_class", "UNAVAILABLE"},
            {"license_status", "NOT_VERIFIED"}, {"geography_status", "GITHUB_RUNNER_ONLY_IRAN_NOT_TESTED"}
        });
    }
    okx_provider["asset_count"] = canonical_assets.size();
    okx_provider["valid_asset_count"] = 0;
    okx_provider["fresh_asset_count"] = 0;
    if (cfss::federation::provider_is_qualified(provider_registry, "okx")) {
        try {
        const auto response = request("/api/v5/market/index-tickers?quoteCcy=USDT");
        okx_provider["http_status"] = 200;
        okx_provider["transport_status"] = "OK";
        std::map<std::string, json> by_inst;
        if (response.contains("data") && response.at("data").is_array()) {
            for (const auto& row : response.at("data")) {
                if (row.is_object()) by_inst[row.value("instId", std::string{})] = row;
            }
        }
        std::size_t valid_count = 0U;
        std::size_t fresh_count = 0U;
        std::size_t asset_index = 0U;
        for (const auto& asset : canonical_assets) {
            const auto base = asset.value("base_symbol", std::string{});
            const auto inst_id = base + "-USDT";
            json record{
                {"canonical_id", asset.value("canonical_id", std::string{})},
                {"symbol", asset.value("symbol", std::string{})},
                {"provider_id", "okx_index"},
                {"provider_asset_id", inst_id},
                {"source_timestamp_ms", nullptr},
                {"retrieved_at_ms", retrieved_at},
                {"source_age_ms", nullptr},
                {"price_usd", nullptr},
                {"freshness_status", "UNAVAILABLE"},
                {"data_quality", "UNAVAILABLE"},
                {"market_scope", "EXCHANGE_INDEX"}, {"field", "price_usd"},
                {"unit", "USD"}, {"quote_currency", "USDT"},
                {"methodology_id", "okx_published_index_v1"},
                {"quality_status", "UNAVAILABLE"}, {"data_class", "UNAVAILABLE"},
                {"license_status", "NOT_VERIFIED"}, {"geography_status", "GITHUB_RUNNER_ONLY_IRAN_NOT_TESTED"}
            };
            const auto it = by_inst.find(inst_id);
            if (it != by_inst.end()) {
                const auto price = number(it->second.value("idxPx", json{}));
                const auto ts_text = it->second.value("ts", std::string{});
                std::int64_t source_ms = 0;
                try { source_ms = std::stoll(ts_text); } catch (...) { source_ms = 0; }
                if (source_ms > 0) {
                    const auto age = retrieved_at - source_ms;
                    record["source_timestamp_ms"] = source_ms;
                    record["source_age_ms"] = age;
                    record["freshness_status"] =
                        (age >= 0 && age <= 60000LL) ? "LIVE" : "STALE";
                } else {
                    record["freshness_status"] = "INVALID_TIMESTAMP";
                }
                if (price && *price > 0.0 && source_ms > 0) {
                    record["price_usd"] = *price;
                    record["data_quality"] = "REAL";
                    record["quality_status"] = "REAL_SINGLE_SOURCE";
                    record["data_class"] = "REAL";
                    ++valid_count;
                    if (record["freshness_status"] == "LIVE") ++fresh_count;
                }
            }
            okx_rows[asset_index++] = std::move(record);
        }
        okx_provider["asset_count"] = okx_rows.size();
        okx_provider["valid_asset_count"] = valid_count;
        okx_provider["fresh_asset_count"] = fresh_count;
        okx_provider["status"] =
            (valid_count == canonical_assets.size() && fresh_count == canonical_assets.size())
                ? "LIVE" : "DEGRADED";
        } catch (const std::exception&) {
            okx_provider["error_code"] = "OKX_INDEX_FETCH_FAILED";
        }
    } else {
        okx_provider["status"] = "BLOCKED_NOT_QUALIFIED";
        okx_provider["error_code"] = "provider_not_production_qualified";
    }

    std::map<std::string, json> coinpaprika_by_id;
    std::map<std::string, json> okx_by_id;
    std::map<std::string, json> coinmetrics_by_id;
    for (const auto& row : coinpaprika_rows) coinpaprika_by_id[row.value("canonical_id", std::string{})] = row;
    for (const auto& row : okx_rows) okx_by_id[row.value("canonical_id", std::string{})] = row;
    for (const auto& row : coinmetrics_rows) coinmetrics_by_id[row.value("canonical_id", std::string{})] = row;
    json comparisons = json::array();
    for (const auto& asset : canonical_assets) {
        const auto id = asset.value("canonical_id", std::string{});
        const auto cp = coinpaprika_by_id.find(id);
        const auto ok = okx_by_id.find(id);
        json comparison{
            {"canonical_id", id},
            {"symbol", asset.value("symbol", std::string{})},
            {"coinpaprika_price_usd", nullptr},
            {"okx_index_price_usd", nullptr},
            {"price_deviation_pct", nullptr},
            {"deviation_status", "NOT_CALIBRATED"}
        };
        if (cp != coinpaprika_by_id.end() && ok != okx_by_id.end()) {
            const auto cp_price = number(cp->second.value("price_usd", json{}));
            const auto ok_price = number(ok->second.value("price_usd", json{}));
            if (cp_price && ok_price && *ok_price > 0.0) {
                comparison["coinpaprika_price_usd"] = *cp_price;
                comparison["okx_index_price_usd"] = *ok_price;
                comparison["price_deviation_pct"] = std::abs(*cp_price - *ok_price) / *ok_price * 100.0;
            }
        }
        comparisons.push_back(std::move(comparison));
    }

    json reference_provider_comparisons = json::array();
    for (const auto& asset : canonical_assets) {
        const auto id = asset.value("canonical_id", std::string{});
        const auto cp = coinpaprika_by_id.find(id);
        const auto cm = coinmetrics_by_id.find(id);
        json comparison{
            {"canonical_id", id},
            {"symbol", asset.value("symbol", std::string{})},
            {"provider_pair", "coinpaprika__coinmetrics_community"},
            {"coinpaprika_price_usd", nullptr},
            {"coinmetrics_reference_price_usd", nullptr},
            {"price_deviation_pct", nullptr},
            {"quote_currency_a", "USD"},
            {"quote_currency_b", "USD"},
            {"timestamp_skew_ms", nullptr},
            {"deviation_status", "NOT_CALIBRATED"},
            {"underlying_constituent_overlap_status", "NOT_VERIFIED"},
            {"fallback_equivalence", "NOT_ESTABLISHED"}
        };
        if (cp != coinpaprika_by_id.end() && cm != coinmetrics_by_id.end()) {
            const auto cp_price = number(cp->second.value("price_usd", json{}));
            const auto cm_price = number(cm->second.value("price_usd", json{}));
            const auto cp_ts_value = cp->second.value("source_timestamp_ms", json{});
            const auto cm_ts_value = cm->second.value("source_timestamp_ms", json{});
            const auto cp_ts = cp_ts_value.is_number_integer() ? cp_ts_value.get<std::int64_t>() : 0LL;
            const auto cm_ts = cm_ts_value.is_number_integer() ? cm_ts_value.get<std::int64_t>() : 0LL;
            if (cp_price && cm_price && *cp_price > 0.0 && *cm_price > 0.0) {
                comparison["coinpaprika_price_usd"] = *cp_price;
                comparison["coinmetrics_reference_price_usd"] = *cm_price;
                comparison["price_deviation_pct"] =
                    std::abs(*cp_price - *cm_price) / ((std::abs(*cp_price) + std::abs(*cm_price)) / 2.0) * 100.0;
                if (cp_ts > 0 && cm_ts > 0) {
                    comparison["timestamp_skew_ms"] = std::llabs(cp_ts - cm_ts);
                    comparison["deviation_status"] = "DIAGNOSTIC_ONLY_NOT_CALIBRATED";
                }
            }
        }
        reference_provider_comparisons.push_back(std::move(comparison));
    }

    // Build exact, field-scoped records and run the same fail-closed router used by
    // production L1. Diagnostic records are not promoted to VERIFIED_REAL.
    json routing_records = json::array();
    const auto append_routing_records = [&](const json& rows, const std::string& interval) {
        for (const auto& row : rows) {
            json record = {
                {"canonical_asset_id", row.value("canonical_id", std::string{})},
                {"canonical_symbol", row.value("symbol", std::string{})},
                {"provider_id", row.value("provider_id", std::string{})},
                {"market_scope", row.value("market_scope", std::string{})},
                {"field", row.value("field", std::string{})},
                {"value", row.value("price_usd", json(nullptr))},
                {"unit", row.value("unit", std::string{})},
                {"quote_currency", row.value("quote_currency", std::string{})},
                {"interval", row.value("interval", interval)},
                {"methodology_id", row.value("methodology_id", std::string{})},
                {"history_start_ms", row.value("source_timestamp_ms", json(nullptr))},
                {"history_end_ms", row.value("source_timestamp_ms", json(nullptr))},
                {"event_timestamp_ms", row.value("source_timestamp_ms", json(nullptr))},
                {"provider_timestamp_ms", row.value("source_timestamp_ms", json(nullptr))},
                {"retrieved_at_ms", row.value("retrieved_at_ms", retrieved_at)},
                {"source_age_ms", row.value("source_age_ms", json(nullptr))},
                {"coverage_ratio", row.value("data_quality", std::string{}) == "REAL" ? 1.0 : 0.0},
                {"missing_intervals", json::array()},
                {"duplicate_count", 0},
                {"quality_status", row.value("quality_status", std::string{"UNAVAILABLE"})},
                {"data_class", row.value("data_class", std::string{"UNAVAILABLE"})},
                {"license_status", row.value("license_status", std::string{"NOT_VERIFIED"})},
                {"geography_status", row.value("geography_status", std::string{"NOT_VERIFIED"})}
            };
            record = cfss::federation::apply_registry_qualification(std::move(record), provider_registry);
            routing_records.push_back(std::move(record));
        }
    };
    append_routing_records(coinpaprika_rows, "ticker");
    append_routing_records(coinmetrics_rows, "1m");
    // OKX index rows are optional venue diagnostics, not required independent market-wide
    // reference sources. Excluding them prevents an unqualified optional feed from degrading
    // the required 18-route CoinPaprika/Coin Metrics reference pair.

    json field_routing = json::array();
    std::size_t routed_count = 0U;
    std::size_t unavailable_count = 0U;
    for (const auto& record : routing_records) {
        auto canonical_contract = record;
        const auto preferred = record.value("provider_id", std::string{});
        canonical_contract["preferred_provider_id"] = preferred;
        std::int64_t max_age_ms = 600000LL;
        if (preferred == "coinmetrics_community") max_age_ms = 180000LL;
        if (preferred == "okx_index") max_age_ms = 60000LL;
        const auto selected = cfss::federation::route_field(
            routing_records, provider_registry, canonical_contract, retrieved_at, max_age_ms);
        const bool provider_qualified =
            cfss::federation::provider_is_qualified(provider_registry, preferred);
        const bool record_usable =
            cfss::federation::record_is_usable(record, retrieved_at, max_age_ms);
        const std::string status = selected ? "ROUTED" : "UNAVAILABLE";
        const std::string reason = selected ? "QUALIFIED_PROVIDER_SELECTED" :
            (!provider_qualified ? "PROVIDER_NOT_QUALIFIED" :
             (!record_usable ? "RECORD_NOT_VERIFIED_REAL_OR_FRESH" :
              "NO_VERIFIED_EQUIVALENT_INDEPENDENT_FALLBACK"));
        if (selected) ++routed_count;
        else ++unavailable_count;
        field_routing.push_back({
            {"canonical_asset_id", record.value("canonical_asset_id", std::string{})},
            {"canonical_symbol", record.value("canonical_symbol", std::string{})},
            {"field", record.value("field", std::string{})},
            {"market_scope", record.value("market_scope", std::string{})},
            {"interval", record.value("interval", std::string{})},
            {"methodology_id", record.value("methodology_id", std::string{})},
            {"preferred_provider_id", preferred},
            {"selected_provider_id", selected ? json(selected->value("provider_id", std::string{})) : json(nullptr)},
            {"status", status},
            {"reason", reason},
            {"provider_qualified", provider_qualified},
            {"record_usable", record_usable},
            {"fallback_equivalence", "EXACT_IDENTITY_AND_VERIFIED_INDEPENDENCE_REQUIRED"}
        });
    }
    const json field_routing_summary = {
        {"routing_contract", "FIELD_LEVEL_FAIL_CLOSED_V1"},
        {"registry_schema_valid", provider_registry.is_object() &&
            provider_registry.contains("providers") && provider_registry.at("providers").is_array()},
        {"records_evaluated", routing_records.size()},
        {"routes_selected", routed_count},
        {"routes_unavailable", unavailable_count},
        {"optional_diagnostic_records_excluded", okx_rows.size()},
        {"excluded_provider_ids", json::array({"okx_index"})},
        {"status", routed_count == routing_records.size() && !routing_records.empty()
            ? "PASS" : "DEGRADED_NO_FULLY_QUALIFIED_FIELD_SOURCE"},
        {"signals_enabled", false},
        {"order_execution_enabled", false}
    };

    const bool technical_pass =
        coinpaprika_provider.value("status", std::string{}) == "LIVE" &&
        coinmetrics_provider.value("status", std::string{}) == "LIVE";
    // Stage 2 federation is between two non-exchange market-wide reference sources.
    // The OKX index remains a separate venue-published diagnostic and cannot satisfy this gate.
    const auto federation = cfss::federation::evaluate_reference_federation(
        provider_registry, reference_provider_comparisons,
        coinpaprika_provider, coinmetrics_provider, "coinpaprika", "coinmetrics_community");
    return {
        {"schema_version", "1.0.0"},
        {"artifact_type", "cfss_market_reference_v1"},
        {"generated_at_ms", retrieved_at},
        {"overlapping_fields", json::array({"price_usd"})},
        {"technical_status", technical_pass ? "PASS" : "INCOMPLETE"},
        {"provider_federation_status", federation.at("status")},
        {"federation_decision", federation},
        {"eligibility_status", federation.at("status") == "PASS" ? "OWNER_ACCEPTED" : "NOT_VERIFIED"},
        {"underlying_constituent_overlap_status", "NOT_VERIFIED"},
        {"price_deviation_calibration_status", "NOT_CALIBRATED"},
        {"providers", json::array({coinpaprika_provider, okx_provider, coinmetrics_provider})},
        {"coinpaprika", {{"assets", coinpaprika_rows}}},
        {"okx_index", {{"assets", okx_rows}}},
        {"coinmetrics_community", {{"assets", coinmetrics_rows}}},
        {"cross_source_comparisons", comparisons},
        {"reference_provider_comparisons", reference_provider_comparisons},
        {"reference_provider_status", federation.at("status") == "PASS"
            ? "TWO_INDEPENDENT_NON_EXCHANGE_PROVIDERS_LIVE"
            : (technical_pass ? "TWO_NON_EXCHANGE_PROVIDERS_LIVE_INDEPENDENCE_OR_ALIGNMENT_UNVERIFIED"
                              : "INCOMPLETE")},
        {"reference_provider_independence_status",
            federation.at("basis").value("independence_status", std::string{"NOT_VERIFIED"})},
        {"field_routing", field_routing},
        {"field_routing_summary", field_routing_summary},
        {"production_eligible", false}
    };
}

inline std::int64_t timestamp(const json& value) {
    if (value.is_number_integer()) return value.get<std::int64_t>();
    if (value.is_string()) {
        try { return std::stoll(value.get<std::string>()); } catch (...) {}
    }
    return 0;
}
inline std::string text(const json& obj, const char* key) {
    if (!obj.contains(key) || obj[key].is_null()) return {};
    if (obj[key].is_string()) return obj[key].get<std::string>();
    return obj[key].dump();
}

struct Instrument {
    std::string id, base, quote, settle;
    double contract_size{0.0};
    double contract_multiplier{0.0};
    double tick_size{0.0};
    double lot_size{0.0};
    double min_size{0.0};
    // USD notional is populated only after an explicit quote-to-USD conversion.
    double turnover{0.0};
    std::int64_t listing_time_ms{0};
    std::string contract_value_currency;
    std::string provider_id{"okx"};
    std::string provider_symbol;
    // Raw turnover is kept in its venue quote currency (currently USDT).
    double turnover_quote{0.0};
    std::string turnover_quote_currency;
};

inline std::optional<double> quote_turnover_usdt(const json& ticker) {
    const auto last = number(ticker.value("last", json{}));
    const auto base_volume = number(ticker.value("volCcy24h", json{}));
    if (!last || !base_volume || *last <= 0.0 || *base_volume <= 0.0) return std::nullopt;
    return *last * *base_volume;
}
inline bool passes_liquidity(double turnover_usd, double threshold_usd = 10000000.0) {
    // Only verified USD-denominated notional may enter this gate.
    return std::isfinite(turnover_usd) && turnover_usd > threshold_usd;
}
inline bool valid_linear_usdt_contract(const json& item, const std::string& base) {
    const auto ct_type = text(item, "ctType");
    const auto positive = [&](const char* key) {
        const auto value = number(item.value(key, json{}));
        return value && *value > 0.0;
    };
    return text(item, "state") == "live" && text(item, "settleCcy") == "USDT" &&
           (ct_type.empty() || ct_type == "linear") && text(item, "ctValCcy") == base &&
           positive("ctVal") && positive("ctMult") && positive("tickSz") &&
           positive("lotSz") && positive("minSz") && timestamp(item.value("listTime", json{})) > 0;
}
inline std::vector<Instrument> select_production_nine_assets(
    const std::vector<Instrument>& all_valid_crypto,
    const std::set<std::string>& required_symbols) {
    if (required_symbols.size() != 9U || !required_symbols.contains("BTC"))
        throw std::invalid_argument("production_universe_must_contain_exactly_nine_assets_including_btc");

    std::map<std::string, Instrument> by_base;
    for (const auto& item : all_valid_crypto) {
        if (!by_base.emplace(item.base, item).second)
            throw std::runtime_error("duplicate_provider_instrument_for_canonical_asset:" + item.base);
    }

    std::vector<Instrument> selected;
    selected.reserve(9U);
    const auto append = [&](const std::string& base) {
        const auto found = by_base.find(base);
        if (found == by_base.end())
            throw std::runtime_error("production_asset_instrument_unavailable:" + base);
        // Universe membership is fixed by the owner-approved manifest.
        // Liquidity is a downstream eligibility gate; it must not silently shrink C10 coverage.
        selected.push_back(found->second);
    };

    append("BTC");
    for (const auto& base : required_symbols) {
        if (base != "BTC") append(base);
    }
    if (selected.size() != 9U)
        throw std::runtime_error("production_universe_selection_not_exactly_nine");
    return selected;
}

inline std::vector<Instrument> select_instruments(
    int target_count, std::vector<Instrument> eligible,
    const std::vector<Instrument>& all_valid_crypto,
    const std::set<std::string>& required_symbols = {}) {
    if (target_count < 1 || target_count > 100)
        throw std::invalid_argument("target_count_invalid");
    if (required_symbols.size() == 9U)
        return select_production_nine_assets(all_valid_crypto, required_symbols);
    std::sort(eligible.begin(), eligible.end(), [](const Instrument& a, const Instrument& b) {
        const bool a_btc = a.base == "BTC";
        const bool b_btc = b.base == "BTC";
        if (a_btc != b_btc) return a_btc;
        return a.turnover > b.turnover;
    });
    const auto btc = std::find_if(eligible.begin(), eligible.end(),
        [](const Instrument& item) { return item.base == "BTC"; });
    if (btc == eligible.end())
        throw std::runtime_error("btc_contract_does_not_pass_liquidity_or_metadata_gates");
    const auto requested_total = static_cast<std::size_t>(target_count) + 1U;
    const auto selection_limit = std::min(requested_total, eligible.size());
    std::vector<Instrument> selected{*btc};
    for (const auto& item : eligible) {
        if (selected.size() >= selection_limit) break;
        if (item.id != btc->id) selected.push_back(item);
    }
    for (const auto& required_base : required_symbols) {
        const auto found = std::find_if(all_valid_crypto.begin(), all_valid_crypto.end(),
            [&](const Instrument& item) { return item.base == required_base; });
        if (found == all_valid_crypto.end()) continue;
        const bool already_selected = std::any_of(selected.begin(), selected.end(),
            [&](const Instrument& item) { return item.id == found->id; });
        if (!already_selected) selected.push_back(*found);
    }
    if (selected.size() < selection_limit)
        throw std::runtime_error("instrument_universe_selection_inconsistent");
    return selected;
}

inline std::vector<Instrument> discover_okx(int target_count, const std::set<std::string>& crypto_symbols,
                                       const std::set<std::string>& required_symbols = {},
                                       std::size_t* eligible_count = nullptr,
                                       std::size_t* declared_count = nullptr,
                                       std::size_t* excluded_non_crypto_count = nullptr) {
    const auto instruments = request("/api/v5/public/instruments?instType=SWAP");
    const auto tickers = request("/api/v5/market/tickers?instType=SWAP");
    std::map<std::string, double> turnover_quote_usdt;
    for (const auto& ticker : tickers["data"]) {
        // OKX documents volCcy24h for derivatives in base currency; convert to quote notional.
        const auto notional = quote_turnover_usdt(ticker);
        if (notional) turnover_quote_usdt[text(ticker, "instId")] = *notional;
    }

    std::vector<Instrument> eligible;
    std::vector<Instrument> all_valid_crypto;
    std::size_t swap_rows = 0U, live_rows = 0U, usdt_settle_rows = 0U, linear_rows = 0U;
    std::size_t excluded_non_crypto = 0U;
    for (const auto& item : instruments["data"]) {
        const auto id = text(item, "instId");
        if (id.size() < 10U || id.substr(id.size() - 10U) != "-USDT-SWAP") continue;
        ++swap_rows;
        if (text(item, "state") != "live") continue;
        ++live_rows;
        if (text(item, "settleCcy") != "USDT") continue;
        ++usdt_settle_rows;

        const auto first_dash = id.find('-');
        const auto second_dash = first_dash == std::string::npos ? std::string::npos : id.find('-', first_dash + 1U);
        const std::string parsed_base = first_dash == std::string::npos ? std::string{} : id.substr(0U, first_dash);
        const std::string base = text(item, "baseCcy").empty() ? parsed_base : text(item, "baseCcy");
        const std::string quote = text(item, "quoteCcy").empty() ? "USDT" : text(item, "quoteCcy");
        if (!is_verified_crypto_underlying(base, crypto_symbols)) {
            ++excluded_non_crypto;
            continue;
        }
        const auto vol = turnover_quote_usdt.find(id);
        const double quote_turnover = vol == turnover_quote_usdt.end() ? 0.0 : vol->second;
        if (!valid_linear_usdt_contract(item, base)) continue;
        ++linear_rows;
        const auto ct = number(item.value("ctVal", json{}));
        const auto mult = number(item.value("ctMult", json{}));
        const auto tick = number(item.value("tickSz", json{}));
        const auto lot = number(item.value("lotSz", json{}));
        const auto minimum = number(item.value("minSz", json{}));
        const auto listing = timestamp(item.value("listTime", json{}));
        const auto value_ccy = text(item, "ctValCcy");
        Instrument parsed{id, base, quote, "USDT", *ct, *mult,
                           *tick, *lot, *minimum, 0.0, listing, value_ccy,
                           "okx", id, 0.0, "USDT"};
        parsed.turnover_quote = quote_turnover;
        parsed.turnover_quote_currency = "USDT";
        all_valid_crypto.push_back(parsed);
        if (passes_liquidity(parsed.turnover)) eligible.push_back(parsed);
        (void)second_dash;
    }
    if (eligible_count) *eligible_count = eligible.size();
    if (declared_count) *declared_count = usdt_settle_rows;
    if (excluded_non_crypto_count) *excluded_non_crypto_count = excluded_non_crypto;
    std::cerr << "OKX_UNIVERSE_DIAGNOSTICS total=" << instruments["data"].size()
              << " usdt_swap_suffix=" << swap_rows << " live=" << live_rows
              << " settle_usdt=" << usdt_settle_rows << " linear_or_unspecified=" << linear_rows
              << " excluded_non_crypto=" << excluded_non_crypto
              << " eligible=" << eligible.size() << " ticker_turnover_quote=" << turnover_quote_usdt.size() << '\n';
    // BTC is a mandatory reference; pinned pending symbols are added after the top-turnover universe.
    return select_instruments(target_count, std::move(eligible), all_valid_crypto, required_symbols);
}


inline std::vector<Instrument> discover_kucoin(
    int target_count, const std::set<std::string>& crypto_symbols,
    const std::set<std::string>& required_symbols = {},
    std::size_t* eligible_count = nullptr,
    std::size_t* declared_count = nullptr,
    std::size_t* excluded_non_crypto_count = nullptr) {
    const auto& contracts = cfss::kucoin::active_contracts_cached();
    std::vector<Instrument> eligible;
    std::vector<Instrument> all_valid_crypto;
    std::size_t excluded_non_crypto = 0U;
    for (const auto& contract : contracts) {
        if (!is_verified_crypto_underlying(contract.base, crypto_symbols)) {
            ++excluded_non_crypto;
            continue;
        }
        Instrument parsed{
            contract.base + "-USDT-SWAP", contract.base, "USDT", "USDT",
            contract.multiplier, 1.0, contract.tick_size, contract.lot_size,
            contract.min_size, 0.0, contract.listing_time_ms,
            contract.base, "kucoin", contract.symbol,
            contract.turnover_24h_quote, contract.quote
        };
        parsed.provider_id = "kucoin";
        parsed.provider_symbol = contract.symbol;
        parsed.turnover_quote = contract.turnover_24h_quote;
        parsed.turnover_quote_currency = contract.quote;
        all_valid_crypto.push_back(parsed);
        if (passes_liquidity(parsed.turnover)) eligible.push_back(parsed);
    }
    if (eligible_count) *eligible_count = eligible.size();
    if (declared_count) *declared_count = contracts.size();
    if (excluded_non_crypto_count) *excluded_non_crypto_count = excluded_non_crypto;
    std::cerr << "KUCOIN_UNIVERSE_DIAGNOSTICS declared=" << contracts.size()
              << " excluded_non_crypto=" << excluded_non_crypto
              << " eligible=" << eligible.size() << '\n';
    return select_instruments(target_count, std::move(eligible), all_valid_crypto, required_symbols);
}

inline std::vector<Instrument> discover(
    int target_count, const std::set<std::string>& crypto_symbols,
    const std::set<std::string>& required_symbols = {},
    std::size_t* eligible_count = nullptr,
    std::size_t* declared_count = nullptr,
    std::size_t* excluded_non_crypto_count = nullptr) {
    try {
        auto selected = discover_okx(target_count, crypto_symbols, required_symbols,
                                     eligible_count, declared_count, excluded_non_crypto_count);
        if (!selected.empty()) return selected;
        std::cerr << "OKX_DISCOVERY_EMPTY; attempting KuCoin public fallback\n";
    } catch (const std::exception& e) {
        std::cerr << "OKX_DISCOVERY_FAILED; attempting KuCoin public fallback: " << e.what() << '\n';
    }
    return discover_kucoin(target_count, crypto_symbols, required_symbols,
                           eligible_count, declared_count, excluded_non_crypto_count);
}

inline json fetch_candles(const Instrument& instrument, std::int64_t start_ms,
                          std::int64_t end_ms) {
    std::map<std::int64_t, json> rows;
    std::optional<std::int64_t> after;
    std::int64_t previous_oldest = end_ms + 1;
    for (int page = 0; page < 250; ++page) {
        std::string path = "/api/v5/market/history-candles?instId=" + encode(instrument.id) +
                           "&bar=1H&limit=300";
        if (after) path += "&after=" + std::to_string(*after);
        const auto payload = request(path);
        const auto page_retrieved_at = utc_iso(now_ms());
        if (payload["data"].empty()) break;
        std::int64_t oldest = std::numeric_limits<std::int64_t>::max();
        for (const auto& row : payload["data"]) {
            if (!row.is_array() || row.size() < 9U) continue;
            const auto ts = timestamp(row[0]);
            if (ts <= 0) continue;
            oldest = std::min(oldest, ts);
            const auto open = number(row[1]), high = number(row[2]), low = number(row[3]);
            const auto close = number(row[4]);
            const auto volume_contracts = number(row[5]);
            const auto volume_base = number(row[6]);
            const auto volume_quote = number(row[7]);
            const bool confirmed = text(json{{"v", row[8]}}, "v") == "1";
            if (ts < start_ms || ts >= end_ms || ts % 3'600'000LL != 0 || !confirmed || ts + 3'600'000LL > end_ms ||
                !open || !high || !low || !close || !volume_contracts || !volume_base || !volume_quote ||
                *open <= 0.0 || *high <= 0.0 || *low <= 0.0 || *close <= 0.0 ||
                *volume_contracts < 0.0 || *volume_base < 0.0 || *volume_quote < 0.0 ||
                *high < std::max({*open, *low, *close}) || *low > std::min({*open, *high, *close}))
                continue;
            rows[ts] = {{"timestamp_ms", ts}, {"open", *open}, {"high", *high},
                        {"low", *low}, {"close", *close}, {"price_currency", instrument.quote},
                        {"volume", *volume_contracts}, {"volume_unit", "contracts"}, {"volume_base", *volume_base},
                        {"volume_base_currency", instrument.base}, {"volume_quote", *volume_quote},
                        {"volume_quote_currency", instrument.quote},
                        {"closed", true}, {"retrieved_at_utc", page_retrieved_at}};
        }
        if (oldest == std::numeric_limits<std::int64_t>::max() || oldest >= previous_oldest || oldest <= start_ms)
            break;
        previous_oldest = oldest;
        after = oldest;
        std::this_thread::sleep_for(std::chrono::milliseconds(110));
    }
    json out = json::array();
    for (const auto& [ts, row] : rows) { (void)ts; out.push_back(row); }
    return out;
}

inline json fetch_recent_candles(const Instrument& instrument, const std::string& bar,
                                    std::int64_t interval_ms, std::int64_t end_ms,
                                    int limit = 100) {
    if ((bar != "1H" && bar != "15m" && bar != "5m") || interval_ms <= 0 || limit < 1 || limit > 300)
        throw std::invalid_argument("recent_candle_request_invalid");
    const auto payload = request("/api/v5/market/candles?instId=" + encode(instrument.id) +
                                  "&bar=" + encode(bar) + "&limit=" + std::to_string(limit));
    const auto retrieved_at = utc_iso(now_ms());
    std::map<std::int64_t, json> rows;
    for (const auto& row : payload["data"]) {
        if (!row.is_array() || row.size() < 9U) continue;
        const auto ts = timestamp(row[0]);
        const auto open = number(row[1]), high = number(row[2]), low = number(row[3]);
        const auto close = number(row[4]);
        const auto volume_contracts = number(row[5]);
        const auto volume_base = number(row[6]);
        const auto volume_quote = number(row[7]);
        const bool confirmed = text(json{{"v", row[8]}}, "v") == "1";
        if (ts <= 0 || ts % interval_ms != 0 || ts + interval_ms > end_ms || !confirmed ||
            !open || !high || !low || !close || !volume_contracts || !volume_base || !volume_quote ||
            *open <= 0.0 || *high <= 0.0 || *low <= 0.0 || *close <= 0.0 ||
            *volume_contracts < 0.0 || *volume_base < 0.0 || *volume_quote < 0.0 ||
            *high < std::max({*open, *low, *close}) ||
            *low > std::min({*open, *high, *close})) continue;
        rows[ts] = {
            {"timestamp_ms", ts}, {"open", *open}, {"high", *high},
            {"low", *low}, {"close", *close}, {"price_currency", instrument.quote},
            {"volume", *volume_contracts}, {"volume_unit", "contracts"},
            {"volume_base", *volume_base}, {"volume_base_currency", instrument.base},
            {"volume_quote", *volume_quote}, {"volume_quote_currency", instrument.quote},
            {"closed", true}, {"retrieved_at_utc", retrieved_at}
        };
    }
    json out = json::array();
    for (const auto& [ts, row] : rows) { (void)ts; out.push_back(row); }
    return out;
}

inline json fetch_funding(const Instrument& instrument, std::int64_t start_ms, std::int64_t end_ms) {
    std::map<std::int64_t, json> rows;
    std::optional<std::int64_t> after;
    std::int64_t previous_oldest = end_ms + 1;
    for (int page = 0; page < 20; ++page) {
        std::string path = "/api/v5/public/funding-rate-history?instId=" + encode(instrument.id) + "&limit=100";
        if (after) path += "&after=" + std::to_string(*after);
        const auto payload = request(path);
        const auto page_retrieved_at = utc_iso(now_ms());
        if (payload["data"].empty()) break;
        std::int64_t oldest = std::numeric_limits<std::int64_t>::max();
        for (const auto& row : payload["data"]) {
            const auto ts = timestamp(row.value("fundingTime", json{}));
            if (ts <= 0) continue;
            oldest = std::min(oldest, ts);
            if (ts < start_ms || ts >= end_ms) continue;
            const auto rate = number(row.value("fundingRate", json{}));
            const auto mark = number(row.value("markPx", json{}));
            rows[ts] = {{"timestamp_ms", ts},
                        {"funding_rate", rate ? json(*rate) : json(nullptr)},
                        {"funding_rate_unit", "fraction"},
                        {"mark_price", mark ? json(*mark) : json(nullptr)},
                        {"mark_price_currency", instrument.quote},
                        {"retrieved_at_utc", page_retrieved_at}};
        }
        if (oldest == std::numeric_limits<std::int64_t>::max() || oldest >= previous_oldest || oldest <= start_ms)
            break;
        previous_oldest = oldest;
        after = oldest;
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
    }
    json out = json::array();
    for (const auto& [ts, row] : rows) { (void)ts; out.push_back(row); }
    return out;
}

inline json fetch_open_interest(const Instrument& instrument, std::int64_t start_ms, std::int64_t end_ms,
                                int max_pages = 12) {
    if (max_pages < 1 || max_pages > 12) throw std::invalid_argument("open_interest_max_pages_invalid");
    std::map<std::int64_t, json> rows;
    std::optional<std::int64_t> after;
    std::int64_t previous_oldest = end_ms + 1;
    for (int page = 0; page < max_pages; ++page) {
        std::string path = "/api/v5/rubik/stat/contracts/open-interest-history?instId=" +
                           encode(instrument.id) + "&period=1H&limit=100";
        if (after) path += "&end=" + std::to_string(*after);
        const auto payload = request(path);
        const auto page_retrieved_at = utc_iso(now_ms());
        if (payload["data"].empty()) break;
        std::int64_t oldest = std::numeric_limits<std::int64_t>::max();
        for (const auto& row : payload["data"]) {
            std::int64_t ts = 0;
            std::optional<double> amount, base_amount, usd_value;
            if (row.is_object()) {
                ts = timestamp(row.value("ts", row.value("timestamp", json{})));
                amount = number(row.value("oi", row.value("openInterestAmount", row.value("openInterest", json{}))));
                base_amount = number(row.value("oiCcy", row.value("openInterestBase", json{})));
                usd_value = number(row.value("oiUsd", row.value("openInterestValue", json{})));
            } else if (row.is_array() && row.size() >= 2U) {
                ts = timestamp(row[0]); amount = number(row[1]);
                if (row.size() >= 3U) base_amount = number(row[2]);
                if (row.size() >= 4U) usd_value = number(row[3]);
            }
            if (ts <= 0) continue;
            oldest = std::min(oldest, ts);
            if (ts < start_ms || ts >= end_ms) continue;
            rows[ts] = {{"timestamp_ms", ts},
                        {"open_interest", amount ? json(*amount) : json(nullptr)},
                        {"open_interest_unit", "contracts"},
                        {"open_interest_base", base_amount ? json(*base_amount) : json(nullptr)},
                        {"open_interest_base_currency", instrument.base},
                        {"open_interest_value_usd", usd_value ? json(*usd_value) : json(nullptr)},
                        {"open_interest_value_currency", "USD"},
                        {"retrieved_at_utc", page_retrieved_at}};
        }
        if (oldest == std::numeric_limits<std::int64_t>::max() || oldest >= previous_oldest || oldest <= start_ms)
            break;
        previous_oldest = oldest;
        after = oldest;
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    json out = json::array();
    for (const auto& [ts, row] : rows) { (void)ts; out.push_back(row); }
    return out;
}

inline double coverage_days(const json& rows) {
    if (!rows.is_array() || rows.size() < 2U) return 0.0;
    const auto first = timestamp(rows.front().value("timestamp_ms", json{}));
    const auto last = timestamp(rows.back().value("timestamp_ms", json{}));
    if (first <= 0 || last <= first) return 0.0;
    return static_cast<double>(last - first) / 86'400'000.0;
}

// شمارش کندل‌ها باید از ابتدای کندل هم‌پوشان با زمان شروع واقعی قرارداد آغاز شود.
inline std::int64_t expected_ohlcv_first_timestamp(std::int64_t start_ms,
                                                    std::int64_t end_ms,
                                                    std::int64_t listing_time_ms,
                                                    std::int64_t interval_ms = 3'600'000LL) {
    if (start_ms <= 0 || end_ms <= start_ms || interval_ms <= 0) return 0;
    const auto effective_start_ms = listing_time_ms > start_ms ? listing_time_ms : start_ms;
    if (effective_start_ms >= end_ms) return 0;
    return effective_start_ms - (effective_start_ms % interval_ms);
}

inline std::int64_t expected_ohlcv_rows(std::int64_t start_ms, std::int64_t end_ms,
                                        std::int64_t listing_time_ms,
                                        std::int64_t interval_ms = 3'600'000LL) {
    const auto first_expected_ms = expected_ohlcv_first_timestamp(
        start_ms, end_ms, listing_time_ms, interval_ms);
    if (first_expected_ms <= 0) return 0;
    return (end_ms - first_expected_ms) / interval_ms;
}

// فقط timestampهای مورد انتظار در شبکهٔ کندلی شمرده می‌شوند؛ ردیف اضافه یا خارج از شبکه
// نمی‌تواند جای یک کندل گمشده را بگیرد.
inline std::size_t ohlcv_present_expected_rows(const json& rows,
                                                std::int64_t start_ms,
                                                std::int64_t end_ms,
                                                std::int64_t listing_time_ms,
                                                std::int64_t interval_ms = 3'600'000LL) {
    if (!rows.is_array() || interval_ms <= 0) return 0U;
    const auto first_expected_ms = expected_ohlcv_first_timestamp(
        start_ms, end_ms, listing_time_ms, interval_ms);
    const auto expected_rows = expected_ohlcv_rows(start_ms, end_ms, listing_time_ms, interval_ms);
    if (first_expected_ms <= 0 || expected_rows <= 0) return 0U;
    std::set<std::int64_t> present;
    for (const auto& row : rows) {
        if (!row.is_object() || !row.contains("timestamp_ms") ||
            !row.at("timestamp_ms").is_number_integer()) continue;
        const auto ts = row.at("timestamp_ms").get<std::int64_t>();
        if (ts < first_expected_ms || ts >= end_ms || ts % interval_ms != 0) continue;
        present.insert(ts);
    }
    return present.size();
}

inline bool ohlcv_series_complete(const json& rows, std::int64_t start_ms,
                                  std::int64_t end_ms, std::int64_t listing_time_ms,
                                  std::int64_t interval_ms = 3'600'000LL) {
    if (!rows.is_array() || interval_ms <= 0) return false;
    const auto first_expected_ms = expected_ohlcv_first_timestamp(
        start_ms, end_ms, listing_time_ms, interval_ms);
    const auto expected_rows = expected_ohlcv_rows(start_ms, end_ms, listing_time_ms, interval_ms);
    if (first_expected_ms <= 0 || expected_rows <= 0) return false;
    std::size_t in_window_rows = 0U;
    std::set<std::int64_t> present;
    for (const auto& row : rows) {
        if (!row.is_object() || !row.contains("timestamp_ms") ||
            !row.at("timestamp_ms").is_number_integer()) continue;
        const auto ts = row.at("timestamp_ms").get<std::int64_t>();
        if (ts < start_ms || ts >= end_ms) continue;
        if (ts < first_expected_ms || ts % interval_ms != 0) return false;
        ++in_window_rows;
        present.insert(ts);
    }
    return in_window_rows == static_cast<std::size_t>(expected_rows) &&
           present.size() == static_cast<std::size_t>(expected_rows);
}

inline double ohlcv_coverage_pct(const json& rows, std::int64_t start_ms,
                                 std::int64_t end_ms, std::int64_t listing_time_ms,
                                 std::int64_t interval_ms = 3'600'000LL) {
    const auto expected_rows = expected_ohlcv_rows(start_ms, end_ms, listing_time_ms, interval_ms);
    if (expected_rows <= 0) return 0.0;
    const auto present = ohlcv_present_expected_rows(rows, start_ms, end_ms,
                                                    listing_time_ms, interval_ms);
    return std::min(100.0, 100.0 * static_cast<double>(present) /
                           static_cast<double>(expected_rows));
}

struct SeriesFreshness {
    json latest_age_ms{nullptr};
    std::int64_t max_age_ms{0};
    std::string status{"UNAVAILABLE"};
};

inline std::int64_t median_series_interval_ms(const json& rows) {
    if (!rows.is_array() || rows.size() < 2U) return 0;
    std::vector<std::int64_t> gaps;
    for (std::size_t i = 1; i < rows.size(); ++i) {
        if (!rows[i - 1U].is_object() || !rows[i].is_object() ||
            !rows[i - 1U].contains("timestamp_ms") || !rows[i].contains("timestamp_ms") ||
            !rows[i - 1U].at("timestamp_ms").is_number_integer() ||
            !rows[i].at("timestamp_ms").is_number_integer()) continue;
        const auto previous = rows[i - 1U].at("timestamp_ms").get<std::int64_t>();
        const auto current = rows[i].at("timestamp_ms").get<std::int64_t>();
        if (current > previous) gaps.push_back(current - previous);
    }
    if (gaps.empty()) return 0;
    if (gaps.size() > 20U) gaps.erase(gaps.begin(), gaps.end() - 20);
    std::sort(gaps.begin(), gaps.end());
    return gaps[(gaps.size() - 1U) / 2U];
}

inline SeriesFreshness evaluate_series_freshness(const json& rows,
                                                  std::int64_t reference_ms,
                                                  std::int64_t interval_multiplier,
                                                  std::int64_t absolute_cap_ms) {
    SeriesFreshness result;
    if (!rows.is_array() || rows.empty() || reference_ms <= 0 ||
        interval_multiplier <= 0 || absolute_cap_ms <= 0) return result;
    const auto& latest = rows.back();
    if (!latest.is_object() || !latest.contains("timestamp_ms") ||
        !latest.at("timestamp_ms").is_number_integer()) return result;
    const auto latest_ms = latest.at("timestamp_ms").get<std::int64_t>();
    if (latest_ms <= 0) return result;
    if (reference_ms >= latest_ms) result.latest_age_ms = reference_ms - latest_ms;
    const auto median_interval_ms = median_series_interval_ms(rows);
    if (median_interval_ms <= 0) return result;
    result.max_age_ms = std::min(absolute_cap_ms, median_interval_ms * interval_multiplier);
    if (reference_ms < latest_ms) {
        result.status = "STALE";
        return result;
    }
    result.status = reference_ms - latest_ms <= result.max_age_ms ? "FRESH" : "STALE";
    return result;
}

inline std::string availability(const json& rows, const char* field, double minimum_days = 0.0) {
    if (!rows.is_array() || rows.empty()) return "UNAVAILABLE";
    for (const auto& row : rows) if (!row.contains(field) || row[field].is_null()) return "PARTIAL";
    if (coverage_days(rows) < minimum_days) return "PARTIAL";
    return "AVAILABLE";
}
inline std::string open_interest_availability(const json& rows, double minimum_days = 29.0) {
    const auto base = availability(rows, "open_interest", minimum_days);
    if (base != "AVAILABLE") return base;
    for (const auto& row : rows) {
        if (!row.contains("open_interest_base") || row["open_interest_base"].is_null() ||
            !row.contains("open_interest_value_usd") || row["open_interest_value_usd"].is_null())
            return "PARTIAL";
    }
    return "AVAILABLE";
}

inline std::size_t normalize_open_interest_rows(json& rows) {
    if (!rows.is_array()) return 0U;
    std::size_t invalid_observations = 0U;
    for (auto& row : rows) {
        if (!row.is_object()) continue;
        for (const char* field : {"open_interest", "open_interest_base", "open_interest_value_usd"}) {
            if (!row.contains(field) || row.at(field).is_null() || !row.at(field).is_number()) continue;
            const double value = row.at(field).get<double>();
            const bool must_be_positive = std::string{field} != "open_interest_base";
            if (!std::isfinite(value) || (must_be_positive ? value <= 0.0 : value < 0.0)) {
                row[field] = nullptr;
                ++invalid_observations;
            }
        }
    }
    return invalid_observations;
}

inline json probe_provider_health(const json& registry = json::object()) {
    const auto checked_at = utc_iso(now_ms());
    struct Probe { const char* id; const char* url; int rank; const char* adapter; };
    const std::vector<Probe> probes{
        {"okx", "https://www.okx.com/api/v5/public/time", 1, "IMPLEMENTED_PRIMARY"},
        {"bybit", "https://api.bybit.com/v5/market/time", 2, "NOT_IMPLEMENTED"},
        {"binance", "https://fapi.binance.com/fapi/v1/ping", 3, "NOT_IMPLEMENTED"},
        {"kucoin", "https://api-futures.kucoin.com/api/v1/timestamp", 4, "IMPLEMENTED_SECONDARY_PARTIAL"},
        {"mexc", "https://contract.mexc.com/api/v1/contract/detail", 5, "NOT_IMPLEMENTED"},
        {"bitget", "https://api.bitget.com/api/v2/mix/market/ticker?productType=USDT-FUTURES&symbol=BTCUSDT", 6, "NOT_IMPLEMENTED"}
    };
    json providers = json::array();
    for (const auto& probe : probes) {
        const std::string provider_id{probe.id};
        if (!cfss::federation::provider_is_qualified(registry, provider_id)) {
            providers.push_back({
                {"provider_id", probe.id}, {"fallback_rank", probe.rank},
                {"endpoint", probe.url}, {"checked_at_utc", checked_at},
                {"connectivity_status", "NOT_PROBED_NOT_QUALIFIED"},
                {"http_status", nullptr}, {"transport_status", "NOT_PROBED"},
                {"adapter_status", probe.adapter},
                {"fallback_status", "BLOCKED_NOT_QUALIFIED"},
                {"fallback_equivalence", "NOT_VERIFIED"},
                {"fallback_reason", "provider_registry_requires_live_license_geography_and_production_qualification"},
                {"circuit_breaker_state", "NOT_APPLICABLE"}
            });
            continue;
        }
        const auto response = get(probe.url, 12L);
        const bool reachable = response.transport == CURLE_OK && response.status == 200;
        std::string fallback_status = provider_id == "okx" ? "PRIMARY" :
            (std::string{probe.adapter} == "REFERENCE_ONLY" ? "REFERENCE_ONLY" : "UNAVAILABLE");
        std::string fallback_equivalence = "NOT_PROVEN";
        std::string fallback_reason = provider_id == "okx" ? "primary_provider" :
            (std::string{probe.adapter} == "REFERENCE_ONLY" ? "not_a_futures_fallback" :
             (!reachable ? "provider_endpoint_unreachable" : "adapter_live_equivalence_not_proven"));
        json entry = {
            {"provider_id", probe.id}, {"fallback_rank", probe.rank}, {"endpoint", probe.url},
            {"checked_at_utc", checked_at},
            {"connectivity_status", reachable ? "HTTP_REACHABLE" : "UNAVAILABLE"},
            {"http_status", response.status},
            {"transport_status", curl_easy_strerror(response.transport)},
            {"adapter_status", probe.adapter},
            {"fallback_status", fallback_status},
            {"fallback_equivalence", fallback_equivalence},
            {"fallback_reason", fallback_reason}
        };
        if (provider_id == "kucoin" && reachable) {
            try {
                const auto live = cfss::kucoin::live_probe("BTC");
                entry["fallback_probe"] = live;
                if (live.value("status", std::string{"FAIL"}) == "PASS") {
                    entry["fallback_status"] = "AVAILABLE_PARTIAL";
                    entry["fallback_equivalence"] = "PARTIAL";
                    entry["fallback_reason"] =
                        "public_live_probe_passed;OHLCV_and_funding_real;hourly_OI_retention_7d_days;30d_OI_remains_PARTIAL";
                } else {
                    entry["fallback_reason"] = "kucoin_public_live_probe_failed";
                }
            } catch (const std::exception& e) {
                entry["fallback_reason"] = std::string{"kucoin_public_live_probe_error:"} + e.what();
            }
        }
        if (provider_id == "okx")
            entry["circuit_breaker_state"] = cfss::resilience::okx_circuit_breaker().state();
        else if (provider_id == "kucoin")
            entry["circuit_breaker_state"] = cfss::resilience::kucoin_circuit_breaker().state();
        else
            entry["circuit_breaker_state"] = "NOT_APPLICABLE";
        providers.push_back(std::move(entry));
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    return {{"schema_version", "1.1.0"}, {"checked_at_utc", checked_at}, {"providers", providers}};
}

inline json fetch_fear_greed() {
    const auto retrieved_at = utc_iso(now_ms());
    const auto response = get("https://api.alternative.me/fng/?limit=0&format=json", 20L);
    if (response.transport != CURLE_OK || response.status != 200)
        return {{"schema_version", "1.0.0"}, {"status", "UNAVAILABLE"},
                {"retrieved_at_utc", retrieved_at}, {"observations", json::array()},
                {"error", "fear_greed_http_or_transport_unavailable"}};
    try {
        const auto payload = json::parse(response.body);
        if (!payload.contains("data") || !payload["data"].is_array())
            throw std::runtime_error("fear_greed_payload_shape_invalid");
        const auto cutoff = now_ms() - 730LL * 86'400'000LL;
        std::map<std::int64_t, json> ordered;
        for (const auto& row : payload["data"]) {
            const auto raw_ts = text(row, "timestamp");
            const auto raw_value = text(row, "value");
            std::int64_t ts = 0;
            int value = -1;
            try { ts = std::stoll(raw_ts) * 1000LL; value = std::stoi(raw_value); }
            catch (...) { continue; }
            if (ts < cutoff || value < 0 || value > 100) continue;
            ordered[ts] = {{"timestamp_ms", ts}, {"value", value},
                           {"classification", text(row, "value_classification")},
                           {"retrieved_at_utc", retrieved_at}};
        }
        json observations = json::array();
        for (const auto& [ts, item] : ordered) { (void)ts; observations.push_back(item); }
        return {{"schema_version", "1.0.0"},
                {"status", observations.empty() ? "UNAVAILABLE" : "AVAILABLE"},
                {"source_id", "alternative_me_fear_greed"},
                {"source_endpoint", "https://api.alternative.me/fng/?limit=0&format=json"},
                {"retrieved_at_utc", retrieved_at}, {"observations", observations}};
    } catch (const std::exception& e) {
        return {{"schema_version", "1.0.0"}, {"status", "UNAVAILABLE"},
                {"retrieved_at_utc", retrieved_at}, {"observations", json::array()},
                {"error", e.what()}};
    }
}

inline json merge_timestamp_rows(const json& historical, const json& recent,
                                  std::int64_t start_ms, std::int64_t end_ms,
                                  std::int64_t interval_ms) {
    std::map<std::int64_t, json> merged;
    const auto add = [&](const json& rows) {
        if (!rows.is_array()) return;
        for (const auto& row : rows) {
            if (!row.is_object()) continue;
            const auto ts = row.value("timestamp_ms", std::int64_t{0});
            if (ts > 0 && ts >= start_ms && ts < end_ms && ts % interval_ms == 0)
                merged[ts] = row;
        }
    };
    add(historical);
    add(recent);
    json result = json::array();
    for (const auto& [ts, row] : merged) { (void)ts; result.push_back(row); }
    return result;
}

// A cached open-interest series is reusable only if every row is complete. An invalid observation is
// stored as null and a cache hit refreshes just the newest page, so without this check the gap would
// never be requested again until it aged out of the 30-day window.
inline bool open_interest_rows_complete(const json& rows) {
    if (!rows.is_array() || rows.empty()) return false;
    for (const auto& row : rows) {
        if (!row.is_object()) return false;
        for (const char* field : {"open_interest", "open_interest_base", "open_interest_value_usd"})
            if (!row.contains(field) || !row.at(field).is_number()) return false;
    }
    return true;
}

inline json cache_key_material(const std::string& instrument_id,
                                std::int64_t window_start_ms) {
    return {
        {"provider_id", "okx"},
        {"venue", "OKX"},
        {"instrument_id", instrument_id},
        {"market_type", "LINEAR_PERPETUAL"},
        {"timeframes", {
            {"candles", "1H"},
            {"funding", "8H"},
            {"open_interest", "1H"}
        }},
        {"window_start_ms", window_start_ms},
        {"window_policy", "ROLLING_2Y_OHLCV_30D_DERIVATIVES"},
        {"normalization_schema_version", "1.0.0"}
    };
}

inline json make_cache_entry(const json& instrument, std::int64_t window_start_ms,
                             std::int64_t window_end_ms) {
    const auto id = instrument.value("instrument_id", std::string{});
    auto metadata = cache_key_material(id, window_start_ms);
    metadata["window_end_ms"] = window_end_ms;
    metadata["data_revision"] = sha256_hex(instrument.dump());
    metadata["cache_key"] = sha256_hex(cache_key_material(id, window_start_ms).dump());
    return metadata;
}

inline bool valid_cache_entry(const json& cache_entries, const json& instrument,
                              const std::string& instrument_id,
                              std::int64_t current_start_ms, std::int64_t current_end_ms) {
    if (!cache_entries.is_object() || !cache_entries.contains(instrument_id) ||
        !instrument.is_object()) return false;
    const auto& metadata = cache_entries.at(instrument_id);
    if (!metadata.is_object()) return false;
    const auto expected = cache_key_material(instrument_id,
        metadata.value("window_start_ms", std::int64_t{0}));
    for (const auto& [key, value] : expected.items()) {
        if (!metadata.contains(key) || metadata.at(key) != value) return false;
    }
    const auto window_start = metadata.value("window_start_ms", std::int64_t{0});
    const auto window_end = metadata.value("window_end_ms", std::int64_t{0});
    if (window_start <= 0 || window_start > current_start_ms ||
        window_end <= 0 || window_end > current_end_ms ||
        current_end_ms - window_end > 10LL * 86'400'000LL) return false;
    const auto expected_key = sha256_hex(expected.dump());
    if (metadata.value("cache_key", std::string{}) != expected_key) return false;
    return metadata.value("data_revision", std::string{}) == sha256_hex(instrument.dump());
}

inline json make_market_cache_snapshot(const std::optional<json>& old_cache,
                                       const json& refreshed_instruments,
                                       std::int64_t window_start_ms,
                                       std::int64_t window_end_ms) {
    std::map<std::string, json> by_instrument;
    json cache_entries = json::object();
    if (old_cache && old_cache->is_object() && old_cache->contains("instruments") &&
        old_cache->at("instruments").is_array()) {
        for (const auto& item : old_cache->at("instruments")) {
            if (!item.is_object() || item.value("provider_id", std::string{"okx"}) != "okx") continue;
            const auto id = item.value("instrument_id", std::string{});
            if (!id.empty()) by_instrument[id] = item;
        }
        if (old_cache->contains("cache_entries") && old_cache->at("cache_entries").is_object())
            cache_entries = old_cache->at("cache_entries");
    }
    if (refreshed_instruments.is_array()) {
        for (const auto& item : refreshed_instruments) {
            if (!item.is_object() || item.value("provider_id", std::string{"okx"}) != "okx") continue;
            const auto id = item.value("instrument_id", std::string{});
            if (id.empty()) continue;
            // این snapshot فقط دادهٔ OKX را نگه می‌دارد؛ fallback نباید زیر کلید cache اولیه ذخیره شود.
            by_instrument[id] = item;
            cache_entries[id] = make_cache_entry(item, window_start_ms, window_end_ms);
        }
    }
    for (auto it = cache_entries.begin(); it != cache_entries.end();) {
        if (!by_instrument.contains(it.key())) it = cache_entries.erase(it);
        else ++it;
    }
    json instruments = json::array();
    for (const auto& [id, item] : by_instrument) { (void)id; instruments.push_back(item); }
    return {
        {"schema_version", "1.0.0"},
        {"cache_contract_version", "1.0.0"},
        {"provider", {{"primary_provider_id", "okx"}}},
        {"cache_policy", {
            {"venue", "OKX"},
            {"market_type", "LINEAR_PERPETUAL"},
            {"timeframes", {{"candles", "1H"}, {"funding", "8H"}, {"open_interest", "1H"}}},
            {"window_policy", "ROLLING_2Y_OHLCV_30D_DERIVATIVES"},
            {"normalization_schema_version", "1.0.0"}
        }},
        {"cache_entries", std::move(cache_entries)},
        {"instruments", std::move(instruments)}
    };
}

inline json collect(int symbol_count, int years,
                       const std::optional<json>& cached_crypto_universe = std::nullopt,
                       const std::optional<json>& cached_market_data = std::nullopt,
                       const std::set<std::string>& required_symbols = {},
                       const std::string& universe_manifest_sha256 = {},
                       const std::string& canonical_id_namespace = {},
                       const json& canonical_assets = json::array(),
                       const json& selection_freeze = json::object(),
                       const json& market_reference = json::object(),
                       const std::optional<std::filesystem::path>& market_cache_path = std::nullopt,
                       const json& provider_registry = json::object()) {
    if (symbol_count < 1 || symbol_count > 100 || years < 1 || years > 2)
        throw std::invalid_argument("symbols_must_be_1_to_100_and_years_1_to_2");
    const auto acquired_ms = now_ms();
    const auto end_ms = (acquired_ms / 3'600'000LL) * 3'600'000LL;
    const auto start_ms = end_ms - static_cast<std::int64_t>(years * 365.25 * 24.0 * 3'600'000.0);
    const auto acquired_text = utc_iso(acquired_ms);
    (void)cached_crypto_universe; // Legacy CoinPaprika cache is deliberately not used by V21.1 production.
    const auto crypto_universe = load_crypto_universe(required_symbols, universe_manifest_sha256, canonical_id_namespace, canonical_assets, selection_freeze);
    std::size_t eligible_count = 0U, declared_count = 0U, excluded_non_crypto_count = 0U;
    const bool okx_qualified = cfss::federation::provider_is_qualified(provider_registry, "okx");
    const bool kucoin_qualified = cfss::federation::provider_is_qualified(provider_registry, "kucoin");
    std::vector<Instrument> selected;
    if (okx_qualified) {
        try {
            selected = discover(symbol_count, crypto_universe.symbols, required_symbols,
                                &eligible_count, &declared_count, &excluded_non_crypto_count);
        } catch (const std::exception&) { selected.clear(); }
    }
    // If OKX discovery is unavailable, use KuCoin only as the complete instrument venue.
    // Its field coverage is validated independently below; no cross-venue field splicing.
    if (selected.empty() && kucoin_qualified) {
        declared_count = canonical_assets.size(); eligible_count = 0U; excluded_non_crypto_count = 0U;
        for (const auto& asset : canonical_assets) {
            const auto base = asset.value("base_symbol", std::string{});
            try {
                const auto contract = cfss::kucoin::find_contract(base);
                if (contract) {
                    Instrument alternative;
                    alternative.base=base; alternative.id=base+"-USDT-SWAP";
                    alternative.quote=contract->quote; alternative.settle=contract->settle;
                    alternative.contract_size=contract->multiplier; alternative.contract_multiplier=1.0;
                    alternative.contract_value_currency=contract->base; alternative.tick_size=contract->tick_size;
                    alternative.lot_size=contract->lot_size; alternative.min_size=contract->min_size;
                    alternative.listing_time_ms=contract->listing_time_ms;
                    alternative.turnover_quote=contract->turnover_24h_quote;
                    alternative.turnover_quote_currency=contract->quote;
                    alternative.provider_id="kucoin"; alternative.provider_symbol=contract->symbol;
                    selected.push_back(std::move(alternative)); continue;
                }
            } catch (const std::exception&) {}
            Instrument unavailable;
            unavailable.base=base; unavailable.id=base+"-USDT-SWAP";
            unavailable.quote="USDT"; unavailable.settle="USDT"; unavailable.provider_id="none_qualified";
            selected.push_back(std::move(unavailable));
        }
    }
    if (selected.empty()) {
        declared_count=canonical_assets.size(); eligible_count=0U; excluded_non_crypto_count=0U;
        for (const auto& asset : canonical_assets) {
            Instrument unavailable;
            unavailable.base=asset.value("base_symbol",std::string{});
            unavailable.id=unavailable.base+"-USDT-SWAP";
            unavailable.quote="USDT"; unavailable.settle="USDT"; unavailable.provider_id="none_qualified";
            selected.push_back(std::move(unavailable));
        }
    }
    const bool selected_uses_okx=!selected.empty() && selected.front().provider_id=="okx";
    const bool selected_uses_kucoin=std::any_of(selected.begin(),selected.end(),
        [](const Instrument& value){return value.provider_id=="kucoin";});
    const bool discovery_fallback_used=selected_uses_kucoin;
    bool fallback_used_any = discovery_fallback_used;
    std::set<std::string> fallback_provider_ids;
    if (selected_uses_kucoin) fallback_provider_ids.insert("kucoin");
    json instruments = json::array();
    std::size_t instrument_index = 0U;
    for (const auto& item : selected) {
        ++instrument_index;
        json candles = json::array(), funding = json::array(), oi = json::array();
        json kucoin_funding = json::array();
        std::string kucoin_funding_instrument_id;
        json errors = json::array();
        Instrument effective_item = item;
        std::string active_provider = item.provider_id;
        std::string provider_instrument_id = item.provider_id == "none_qualified"
            ? "UNAVAILABLE" : (item.provider_symbol.empty() ? item.id : item.provider_symbol);
        std::string primary_provider_error = item.provider_id == "none_qualified"
            ? "no_qualified_venue_provider" : std::string{};
        bool item_fallback_used = item.provider_id != "okx" && item.provider_id != "none_qualified";
        const json* cached_instrument = nullptr;
        if (item.provider_id == "okx" && cached_market_data && cached_market_data->is_object() &&
            cached_market_data->contains("instruments") &&
            cached_market_data->at("instruments").is_array()) {
            for (const auto& cached_item : cached_market_data->at("instruments")) {
                if (cached_item.value("instrument_id", std::string{}) == item.id) {
                    cached_instrument = &cached_item;
                    break;
                }
            }
        }
        if (cached_instrument) {
            const bool has_entries = cached_market_data && cached_market_data->contains("cache_entries") &&
                cached_market_data->at("cache_entries").is_object();
            if (!has_entries || !valid_cache_entry(cached_market_data->at("cache_entries"),
                    *cached_instrument, item.id, start_ms, end_ms))
                cached_instrument = nullptr;
        }
        bool has_valid_candle_cache = cached_instrument &&
            cached_instrument->contains("candles") && cached_instrument->at("candles").is_array() &&
            !cached_instrument->at("candles").empty();
        if (has_valid_candle_cache) {
            const auto& cached_candles = cached_instrument->at("candles");
            const auto first_cached_ms = cached_candles.front().value("timestamp_ms", std::int64_t{0});
            const auto last_cached_ms = cached_candles.back().value("timestamp_ms", std::int64_t{0});
            const auto effective_start_ms = item.listing_time_ms > start_ms
                ? item.listing_time_ms : start_ms;
            const auto cached_end_exclusive = last_cached_ms > 0
                ? last_cached_ms + 3'600'000LL : 0;
            has_valid_candle_cache = first_cached_ms > 0 &&
                first_cached_ms <= effective_start_ms + 3LL * 3'600'000LL &&
                last_cached_ms > 0 && end_ms >= cached_end_exclusive &&
                end_ms - cached_end_exclusive <= 10LL * 86'400'000LL &&
                ohlcv_series_complete(cached_candles, start_ms, cached_end_exclusive,
                                      item.listing_time_ms);
        }
        bool oi_cache_complete = false;
        if (cached_instrument && cached_instrument->contains("open_interest") &&
            cached_instrument->at("open_interest").is_array() &&
            !cached_instrument->at("open_interest").empty()) {
            const auto& cached_oi = cached_instrument->at("open_interest");
            const auto first_oi_ms = cached_oi.front().value("timestamp_ms", std::int64_t{0});
            const auto last_oi_ms = cached_oi.back().value("timestamp_ms", std::int64_t{0});
            oi_cache_complete = open_interest_rows_complete(cached_oi) &&
                first_oi_ms > 0 && last_oi_ms > first_oi_ms &&
                last_oi_ms - first_oi_ms >= 25LL * 86'400'000LL &&
                end_ms >= last_oi_ms && end_ms - last_oi_ms <= 3LL * 86'400'000LL;
        }
        std::cout << "L1_COLLECT_START " << instrument_index << "/" << selected.size()
                  << " instrument=" << item.id
                  << " ohlcv_cache=" << (has_valid_candle_cache ? "HIT" : "BACKFILL")
                  << " oi_cache=" << (oi_cache_complete ? "HIT" : "BACKFILL") << std::endl;
        if (item.provider_id == "okx") {
            try {
                if (has_valid_candle_cache) {
                    const auto recent = fetch_recent_candles(item, "1H", 3'600'000LL, end_ms, 300);
                    candles = merge_timestamp_rows(cached_instrument->at("candles"), recent,
                                                    start_ms, end_ms, 3'600'000LL);
                } else {
                    candles = fetch_candles(item, start_ms, end_ms);
                }
            } catch (const std::exception& e) {
                errors.push_back(std::string{"ohlcv:"} + e.what());
                if (has_valid_candle_cache) candles = cached_instrument->at("candles");
            }
            try {
                const auto fresh = fetch_funding(item, end_ms - 30LL * 86'400'000LL, end_ms);
                const auto old = cached_instrument && cached_instrument->contains("funding")
                    ? cached_instrument->at("funding") : json::array();
                funding = merge_timestamp_rows(old, fresh, end_ms - 30LL * 86'400'000LL,
                                                end_ms, 1LL);
            } catch (const std::exception& e) {
                errors.push_back(std::string{"funding:"} + e.what());
                if (cached_instrument && cached_instrument->contains("funding") &&
                    cached_instrument->at("funding").is_array())
                    funding = cached_instrument->at("funding");
            }
            // A secondary funding candidate is fetched independently and routed only
            // when the provider pair has a documented independence assessment.
            if (kucoin_qualified &&
                cfss::federation::independence_pair_verified(provider_registry, "okx", "kucoin")) {
                try {
                    const auto fallback_contract = cfss::kucoin::find_contract(item.base);
                    if (fallback_contract) {
                        kucoin_funding_instrument_id = fallback_contract->symbol;
                        kucoin_funding = cfss::kucoin::fetch_funding(
                            *fallback_contract, end_ms - 30LL * 86'400'000LL, end_ms);
                    }
                } catch (const std::exception& e) {
                    errors.push_back(std::string{"funding_fallback:kucoin:"} + e.what());
                }
            }
            try {
                const auto fresh = fetch_open_interest(item, end_ms - 30LL * 86'400'000LL, end_ms,
                                                       oi_cache_complete ? 1 : 12);
                const auto old = cached_instrument && cached_instrument->contains("open_interest")
                    ? cached_instrument->at("open_interest") : json::array();
                oi = merge_timestamp_rows(old, fresh, end_ms - 30LL * 86'400'000LL,
                                           end_ms, 1LL);
            } catch (const std::exception& e) {
                errors.push_back(std::string{"open_interest:"} + e.what());
                if (cached_instrument && cached_instrument->contains("open_interest") &&
                    cached_instrument->at("open_interest").is_array())
                    oi = cached_instrument->at("open_interest");
            }
            // Do not splice another venue's derivatives fields into an OKX contract.
            // KuCoin can become the whole instrument source only when OKX discovery is unavailable.
            for (const auto& error : errors) {
                if (!error.is_string()) continue;
                if (!primary_provider_error.empty()) primary_provider_error += " | ";
                primary_provider_error += error.get<std::string>();
            }
            if (primary_provider_error.empty() && (candles.empty() || funding.empty() || oi.empty()))
                primary_provider_error="primary_series_empty_or_incomplete";
        } else if (item.provider_id == "kucoin") {
            try {
                const auto contract = cfss::kucoin::find_contract(item.base);
                if (!contract) throw std::runtime_error("kucoin_contract_not_found");
                const auto bundle = cfss::kucoin::fetch_bundle(
                    *contract, start_ms, end_ms,
                    end_ms - 30LL * 86'400'000LL,
                    end_ms - 7LL * 86'400'000LL);
                candles = bundle.candles;
                funding = bundle.funding;
                oi = bundle.open_interest;
                errors = bundle.errors;
                active_provider = "kucoin";
                provider_instrument_id = contract->symbol;
                item_fallback_used = true;
                effective_item.contract_size = contract->multiplier;
                effective_item.contract_multiplier = 1.0;
                effective_item.contract_value_currency = contract->base;
                effective_item.tick_size = contract->tick_size;
                effective_item.lot_size = contract->lot_size;
                effective_item.min_size = contract->min_size;
                effective_item.listing_time_ms = contract->listing_time_ms;
                effective_item.turnover = 0.0;
                effective_item.turnover_quote = contract->turnover_24h_quote;
                effective_item.turnover_quote_currency = contract->quote;
                effective_item.provider_symbol = contract->symbol;
            } catch (const std::exception& e) {
                errors.push_back(std::string{"fallback:kucoin:"} + e.what());
            }
        } else if (item.provider_id == "none_qualified") {
            errors.push_back("provider:no_fully_qualified_independent_provider_pair");
        } else {
            errors.push_back("provider:unsupported_provider_id:" + item.provider_id);
        }
        if (item_fallback_used) {
            fallback_used_any = true;
            fallback_provider_ids.insert(active_provider);
        }
        // صفر برای OI دلاری/قراردادی در قرارداد داده معتبر نیست؛ آن را گمشده ثبت می‌کنیم،
        // نه اینکه کل اسکن را متوقف کنیم یا مقدار ساختگی جایگزین کنیم.
        const auto invalid_oi_observations = normalize_open_interest_rows(oi);
        if (invalid_oi_observations > 0U)
            errors.push_back("open_interest_nonpositive_observations:" +
                             std::to_string(invalid_oi_observations));
        const double coverage = ohlcv_coverage_pct(
            candles, start_ms, end_ms, effective_item.listing_time_ms);
        const bool ohlcv_complete = ohlcv_series_complete(
            candles, start_ms, end_ms, effective_item.listing_time_ms);
        auto funding_freshness = evaluate_series_freshness(
            funding, end_ms, 2LL, 24LL * 60LL * 60LL * 1000LL);
        const auto oi_freshness = evaluate_series_freshness(
            oi, end_ms, 3LL, 3LL * 60LL * 60LL * 1000LL);
        auto funding_status = availability(funding, "funding_rate", 29.0);
        auto oi_status = open_interest_availability(oi, 29.0);
        if (funding_status == "AVAILABLE" && funding_freshness.status != "FRESH")
            funding_status = "PARTIAL";
        if (oi_status == "AVAILABLE" && oi_freshness.status != "FRESH")
            oi_status = "PARTIAL";
        // Route every derivatives field independently. Exact venue+instrument scope
        // prevents silent cross-venue substitution of funding, OI or futures OHLCV.
        const auto registry_field_status = [&](const std::string& provider_id,const char* key) {
            if(provider_registry.is_object() && provider_registry.contains("providers") &&
               provider_registry.at("providers").is_array()) {
                for(const auto& provider:provider_registry.at("providers"))
                    if(provider.value("provider_id",std::string{})==provider_id)
                        return provider.value(key,std::string{"NOT_VERIFIED"});
            }
            return std::string{"NOT_VERIFIED"};
        };
        std::string canonical_asset_id=item.base;
        for(const auto& asset:canonical_assets)
            if(asset.value("base_symbol",std::string{})==item.base) {
                canonical_asset_id=asset.value("canonical_id",item.base); break;
            }
        const std::string exact_market_scope="LINEAR_PERPETUAL:"+active_provider+":"+provider_instrument_id;
        const auto make_field_record = [&](const std::string& provider_id,
            const std::string& source_instrument_id, const std::string& field,
            const std::string& unit, const std::string& interval,
            const std::string& methodology, std::int64_t history_start_ms,
            const json& rows, bool valid, const char* value_key) -> json {
            if (!valid || !rows.is_array() || rows.empty()) return nullptr;
            const auto& latest = rows.back();
            if (!latest.is_object() || !latest.contains("timestamp_ms") ||
                !latest.at("timestamp_ms").is_number_integer() ||
                !latest.contains(value_key) || !latest.at(value_key).is_number()) return nullptr;
            const auto latest_ms = latest.at("timestamp_ms").get<std::int64_t>();
            const double value = latest.at(value_key).get<double>();
            if (latest_ms <= 0 || !std::isfinite(value)) return nullptr;
            return json{
                {"provider_id",provider_id},{"provider_instrument_id",source_instrument_id},
                {"source_instrument_scope","LINEAR_PERPETUAL:"+provider_id+":"+source_instrument_id},
                {"canonical_asset_id",canonical_asset_id},{"market_scope","LINEAR_PERPETUAL"},
                {"field",field},{"unit",unit},{"quote_currency",item.quote},
                {"interval",interval},{"methodology_id",methodology},
                {"history_start_ms",history_start_ms},{"history_end_ms",end_ms},
                {"value",value},{"data_class","REAL"},{"quality_status","VERIFIED_REAL"},
                {"event_timestamp_ms",latest_ms},{"retrieved_at_ms",now_ms()},
                {"license_status",registry_field_status(provider_id,"license_status")},
                {"geography_status",registry_field_status(provider_id,"geography_status")}
            };
        };
        const auto route_series = [&](const std::string& field,const std::string& unit,
            const std::string& interval,const std::string& methodology,
            std::int64_t history_start_ms,std::int64_t max_age_ms,
            const json& primary_record,const json& fallback_record) {
            json records=json::array();
            if(primary_record.is_object()) records.push_back(primary_record);
            if(fallback_record.is_object()) records.push_back(fallback_record);
            json result={{"field",field},{"observed_provider_id",active_provider},
                {"selected_provider_id",nullptr},{"provider_instrument_id",nullptr},
                {"source_instrument_scope",nullptr},{"candidate_provider_ids",json::array()},
                {"status",records.empty()?"UNAVAILABLE":"PARTIAL"},
                {"reason","FIELD_COVERAGE_OR_FRESHNESS_NOT_ACCEPTABLE"},
                {"market_scope","LINEAR_PERPETUAL"},{"unit",unit},{"interval",interval}};
            for(const auto& candidate:records)
                result["candidate_provider_ids"].push_back(candidate.value("provider_id",std::string{}));
            const json contract={{"preferred_provider_id",active_provider},
                {"canonical_asset_id",canonical_asset_id},{"market_scope","LINEAR_PERPETUAL"},
                {"source_instrument_scope",exact_market_scope},
                {"field",field},{"unit",unit},{"quote_currency",item.quote},
                {"interval",interval},{"methodology_id",methodology},
                {"history_start_ms",history_start_ms},{"history_end_ms",end_ms}};
            const auto chosen=cfss::federation::route_field(records,provider_registry,
                contract,now_ms(),max_age_ms);
            if(!chosen) {
                result["reason"]=records.empty()?"NO_VALID_PROVIDER_CANDIDATE":
                    "NO_QUALIFIED_PROVIDER_OR_EXACT_FIELD_CONTRACT_MISMATCH";
                return result;
            }
            result["selected_provider_id"]=chosen->value("provider_id",std::string{});
            result["provider_instrument_id"]=chosen->value("provider_instrument_id",std::string{});
            result["source_instrument_scope"]=chosen->value("source_instrument_scope",std::string{});
            result["routing_mode"]=result["selected_provider_id"]==active_provider?"PRIMARY":"FALLBACK";
            result["status"]="ROUTED";
            result["reason"]="QUALIFIED_PROVIDER_SELECTED_FOR_EXACT_CANONICAL_FIELD_CONTRACT";
            return result;
        };
        const auto latest_candle_ms=candles.empty()?0LL:candles.back().value("timestamp_ms",std::int64_t{0});
        const auto route_now_ms=now_ms();
        const bool candles_fresh=latest_candle_ms>0 && route_now_ms>=latest_candle_ms &&
            route_now_ms-latest_candle_ms<=3LL*3'600'000LL;
        const bool ohlcv_route_valid=ohlcv_complete&&candles_fresh;
        auto kucoin_funding_freshness=evaluate_series_freshness(
            kucoin_funding,end_ms,2LL,24LL*60LL*60LL*1000LL);
        auto kucoin_funding_status=availability(kucoin_funding,"funding_rate",29.0);
        if(kucoin_funding_status=="AVAILABLE" && kucoin_funding_freshness.status!="FRESH")
            kucoin_funding_status="PARTIAL";
        const bool funding_route_valid=funding_status=="AVAILABLE"&&funding_freshness.status=="FRESH"&&
            median_series_interval_ms(funding)==8LL*60LL*60LL*1000LL;
        const bool kucoin_funding_route_valid=kucoin_funding_status=="AVAILABLE"&&
            kucoin_funding_freshness.status=="FRESH"&&
            median_series_interval_ms(kucoin_funding)==8LL*60LL*60LL*1000LL;
        const bool oi_route_valid=oi_status=="AVAILABLE"&&oi_freshness.status=="FRESH"&&
            median_series_interval_ms(oi)==60LL*60LL*1000LL;
        const auto primary_ohlcv_record=make_field_record(active_provider,provider_instrument_id,
            "perpetual_ohlcv","OHLCV_CONTRACTS_AND_QUOTE_VOLUME","1h",
            "venue_closed_1h_ohlcv_v1",start_ms,candles,ohlcv_route_valid,"close");
        const auto primary_funding_record=make_field_record(active_provider,provider_instrument_id,
            "funding_rate","fraction","8h","venue_funding_settlement_fraction_v1",
            end_ms-30LL*86'400'000LL,funding,funding_route_valid,"funding_rate");
        const auto kucoin_funding_record=make_field_record("kucoin",kucoin_funding_instrument_id,
            "funding_rate","fraction","8h","venue_funding_settlement_fraction_v1",
            end_ms-30LL*86'400'000LL,kucoin_funding,kucoin_funding_route_valid,"funding_rate");
        const auto primary_oi_record=make_field_record(active_provider,provider_instrument_id,
            "open_interest","contracts_base_usd","1h","venue_open_interest_contract_base_usd_v1",
            end_ms-30LL*86'400'000LL,oi,oi_route_valid,"open_interest_value_usd");
        const auto ohlcv_route=route_series("perpetual_ohlcv","OHLCV_CONTRACTS_AND_QUOTE_VOLUME",
            "1h","venue_closed_1h_ohlcv_v1",start_ms,3LL*60LL*60LL*1000LL,
            primary_ohlcv_record,nullptr);
        const auto funding_route=route_series("funding_rate","fraction","8h",
            "venue_funding_settlement_fraction_v1",end_ms-30LL*86'400'000LL,
            24LL*60LL*60LL*1000LL,primary_funding_record,kucoin_funding_record);
        if(funding_route.at("selected_provider_id").is_string() &&
           funding_route.at("selected_provider_id").get<std::string>()=="kucoin" &&
           active_provider!="kucoin") {
            funding=kucoin_funding;
            funding_freshness=evaluate_series_freshness(
                funding,end_ms,2LL,24LL*60LL*60LL*1000LL);
            funding_status=availability(funding,"funding_rate",29.0);
            if(funding_status=="AVAILABLE" && funding_freshness.status!="FRESH")
                funding_status="PARTIAL";
            item_fallback_used=true;
            fallback_used_any=true;
            fallback_provider_ids.insert("kucoin");
        }
        const auto oi_route=route_series("open_interest","contracts_base_usd","1h",
            "venue_open_interest_contract_base_usd_v1",end_ms-30LL*86'400'000LL,
            3LL*60LL*60LL*1000LL,primary_oi_record,nullptr);
        json field_routing=json::array({ohlcv_route,funding_route,oi_route});
        const auto routed_provider=[&](std::size_t index) {
            const auto& route=field_routing.at(index);
            return route.at("selected_provider_id").is_string()
                ? route.at("selected_provider_id").get<std::string>() : std::string{"UNAVAILABLE"};
        };
        const json field_providers={
            {"ohlcv",{{"provider_id",routed_provider(0)},{"observed_provider_id",active_provider},{"status",field_routing.at(0).at("status")}}},
            {"funding",{{"provider_id",routed_provider(1)},{"observed_provider_id",active_provider},{"status",field_routing.at(1).at("status")}}},
            {"open_interest",{{"provider_id",routed_provider(2)},{"observed_provider_id",active_provider},{"status",field_routing.at(2).at("status")}}}
        };
        const bool kucoin_active=active_provider=="kucoin";
        const bool provider_unavailable = active_provider == "none_qualified";
        const auto routed_provider_for = [&](std::size_t index) {
            const auto& route=field_routing.at(index);
            return route.at("selected_provider_id").is_string()
                ? route.at("selected_provider_id").get<std::string>() : std::string{"UNAVAILABLE"};
        };
        const auto field_endpoint = [&](std::size_t index,const std::string& okx_path,
                                        const std::string& kucoin_url) {
            const auto selected_provider=routed_provider_for(index);
            if(selected_provider=="kucoin") return kucoin_url;
            if(selected_provider=="okx") return okx_path;
            return std::string{"UNAVAILABLE_NO_QUALIFIED_FIELD_PROVIDER"};
        };
        const std::string instrument_endpoint = provider_unavailable ? "UNAVAILABLE_NO_QUALIFIED_PROVIDER" :
            (kucoin_active ? "https://api-futures.kucoin.com/api/v1/contracts/active"
                           : "/api/v5/public/instruments?instType=SWAP");
        const std::string ticker_endpoint = provider_unavailable ? "UNAVAILABLE_NO_QUALIFIED_PROVIDER" :
            (kucoin_active ? "https://api-futures.kucoin.com/api/v1/contracts/active"
                           : "/api/v5/market/tickers?instType=SWAP");
        const std::string ohlcv_endpoint = field_endpoint(0,"/api/v5/market/history-candles",
            "https://api-futures.kucoin.com/api/v1/kline/query");
        const std::string funding_endpoint = field_endpoint(1,"/api/v5/public/funding-rate-history",
            "https://api-futures.kucoin.com/api/v1/contract/funding-rates");
        const std::string open_interest_endpoint = field_endpoint(2,
            "/api/v5/rubik/stat/contracts/open-interest-history",
            "https://api.kucoin.com/api/ua/v2/market/open-interest");
        json provenance = {
            {"instrument_endpoint", instrument_endpoint},
            {"ticker_endpoint", ticker_endpoint},
            {"ohlcv_endpoint", ohlcv_endpoint},
            {"funding_endpoint", funding_endpoint},
            {"open_interest_endpoint", open_interest_endpoint},
            {"retrieved_at_utc", utc_iso(now_ms())},
            {"provider_instrument_id", provider_instrument_id},
            {"field_providers", field_providers},
            {"field_routing", field_routing},
            {"fallback_used", item_fallback_used}
        };
        if (!primary_provider_error.empty())
            provenance["primary_provider_error"] = primary_provider_error;
        instruments.push_back({
            {"instrument_id", effective_item.id},
            {"unified_symbol", effective_item.base + "/USDT:USDT"},
            {"base", effective_item.base}, {"quote", effective_item.quote}, {"settle", effective_item.settle},
            {"contract_type", "linear_perpetual"},
            {"contract_size", provider_unavailable ? json(nullptr) : json(effective_item.contract_size)},
            {"contract_multiplier", provider_unavailable ? json(nullptr) : json(effective_item.contract_multiplier)},
            {"contract_value_currency", provider_unavailable ? json(nullptr) : json(effective_item.contract_value_currency)},
            {"tick_size", provider_unavailable ? json(nullptr) : json(effective_item.tick_size)},
            {"lot_size", provider_unavailable ? json(nullptr) : json(effective_item.lot_size)},
            {"min_size", provider_unavailable ? json(nullptr) : json(effective_item.min_size)},
            {"listing_time_ms", provider_unavailable ? json(nullptr) : json(effective_item.listing_time_ms)},
            {"turnover_24h_usd", (provider_unavailable || effective_item.turnover <= 0.0) ? json(nullptr) : json(effective_item.turnover)},
            {"turnover_24h_quote", (provider_unavailable || effective_item.turnover_quote <= 0.0) ? json(nullptr) : json(effective_item.turnover_quote)},
            {"turnover_24h_quote_currency", provider_unavailable ? "UNAVAILABLE" : effective_item.turnover_quote_currency},
            {"liquidity_threshold_usd", 10000000.0},
            {"liquidity_status", provider_unavailable ? "UNAVAILABLE" :
                (effective_item.turnover > 0.0
                    ? (passes_liquidity(effective_item.turnover) ? "ELIGIBLE" : "BELOW_THRESHOLD_PINNED")
                    : (effective_item.turnover_quote > 0.0 ? "UNAVAILABLE_USD_CONVERSION_NOT_VERIFIED" : "UNAVAILABLE"))},
            {"provider_id", active_provider}, {"field_providers", field_providers},
            {"field_routing", field_routing},
            {"timeframe", "1h"}, {"candles", candles},
            {"provenance", provenance},
            {"funding", funding}, {"open_interest", oi},
            {"availability", {
                {"ohlcv", ohlcv_complete ? "AVAILABLE" : (candles.empty() ? "UNAVAILABLE" : "PARTIAL")},
                {"funding", funding_status},
                {"open_interest", oi_status}
            }},
            {"coverage", {
                {"ohlcv_rows", candles.size()}, {"funding_rows", funding.size()},
                {"open_interest_rows", oi.size()}, {"ohlcv_coverage_pct", std::min(100.0, coverage)},
                {"funding_coverage_days", coverage_days(funding)},
                {"open_interest_coverage_days", coverage_days(oi)},
                {"funding_latest_age_ms", funding_freshness.latest_age_ms},
                {"funding_max_age_ms", funding_freshness.max_age_ms},
                {"funding_freshness_status", funding_freshness.status},
                {"open_interest_latest_age_ms", oi_freshness.latest_age_ms},
                {"open_interest_max_age_ms", oi_freshness.max_age_ms},
                {"open_interest_freshness_status", oi_freshness.status}
            }},
            {"errors", errors}
        });
        std::cout << "L1_COLLECT_DONE " << instrument_index << "/" << selected.size()
                  << " instrument=" << item.id
                  << " candles=" << candles.size()
                  << " funding=" << funding.size()
                  << " oi=" << oi.size()
                  << " errors=" << errors.size() << std::endl;
        if (market_cache_path &&
            (instrument_index % 25U == 0U || instrument_index == selected.size())) {
            const json snapshot = selected_uses_okx
                ? make_market_cache_snapshot(cached_market_data, instruments, start_ms, end_ms)
                : json{
                    {"schema_version", "1.0.0"},
                    {"cache_contract_version", "1.0.0"},
                    {"provider", {{"primary_provider_id", "NONE_QUALIFIED"}}},
                    {"cache_policy", {{"venue", "NONE_QUALIFIED"},
                                      {"window_policy", "NO_CACHE_WITHOUT_QUALIFIED_PROVIDER"}}},
                    {"cache_entries", json::object()},
                    {"instruments", json::array()}
                };
            cfss::write_file_atomic(*market_cache_path, snapshot.dump(2) + "\n", false);
            std::cout << "L1_CACHE_CHECKPOINT instruments="
                      << snapshot.at("instruments").size() << std::endl;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
    }
    const char* commit = std::getenv("GITHUB_SHA");
    const auto provider_health = probe_provider_health(provider_registry);
    const auto fear_greed = fetch_fear_greed();
    json selected_ids = json::array();
    std::string scan_material = "1h|" + std::to_string(start_ms) + "|" + std::to_string(end_ms) + "|";
    for (const auto& item : selected) {
        selected_ids.push_back(item.id);
        scan_material += item.id + ":" + item.provider_id + ":" + item.provider_symbol + ";";
    }
    const std::string run_id = "cfss-cpp-" + std::to_string(acquired_ms);
    const char* workflow_run_id_env = std::getenv("GITHUB_RUN_ID");
    const char* workflow_run_attempt_env = std::getenv("GITHUB_RUN_ATTEMPT");
    const std::string scan_id = make_scan_id(
        scan_material, run_id,
        workflow_run_id_env ? std::string{workflow_run_id_env} : std::string{},
        workflow_run_attempt_env ? std::string{workflow_run_attempt_env} : std::string{});
    return {
        {"schema_version", "1.2.0"},
        {"run_id", run_id},
        {"scan_id", scan_id},
        {"producer", {{"name", "cfss-cpp-l1-collector"}, {"version", "1.0.0"},
                      {"source_commit", commit ? json(commit) : json(nullptr)}}},
        {"acquired_at_utc", acquired_text},
        {"window", {{"timeframe", "1h"}, {"start_ms", start_ms}, {"end_ms", end_ms}}},
        {"provider", {{"primary_provider_id", selected_uses_okx ? "okx" :
                                                       (selected_uses_kucoin ? "kucoin" : "NONE_QUALIFIED")},
                      {"display_name", selected_uses_okx ? "Qualified OKX primary provider" :
                          (selected_uses_kucoin ? "Qualified KuCoin primary provider; field coverage may be partial"
                                                 : "No qualified venue provider; fail closed")},
                      {"fallback_used", fallback_used_any},
                      {"fallback_provider_ids", json(std::vector<std::string>(fallback_provider_ids.begin(), fallback_provider_ids.end()))}}},
        {"provider_health", provider_health}, {"fear_greed", fear_greed},
        {"market_reference", market_reference},
        {"crypto_universe", crypto_universe.artifact},
        {"universe", {{"declared_usdt_swap_count", declared_count},
                      {"crypto_universe_status", "OWNER_MANIFEST_VERIFIED"},
                      {"crypto_universe_source", "owner_manifest"},
                      {"crypto_universe_symbol_count", crypto_universe.symbols.size()},
                      {"crypto_universe_symbols_sha256", crypto_universe.artifact.at("symbols_sha256")},
                      {"crypto_universe_manifest_sha256", crypto_universe.artifact.at("manifest_sha256")},
                      {"crypto_universe_selection_freeze_status", "NOT_VERIFIED"},
                      {"excluded_non_crypto_count", excluded_non_crypto_count},
                      {"eligible_count", eligible_count},
                      {"selected_count", selected.size()}, {"target_count", symbol_count},
                      {"liquidity_threshold_usd", 10000000.0},
                      {"selection_method", selected_uses_kucoin
                          ? "owner_manifest_exact_nine_assets_with_kucoin_primary_after_okx_unavailable"
                          : (selected_uses_okx
                              ? "owner_manifest_exact_nine_assets_with_okx_primary"
                              : "owner_manifest_exact_nine_assets_no_qualified_provider")},
                      {"selection_timestamp_utc", acquired_text},
                      {"selected_instrument_ids", selected_ids}}},
        {"instruments", instruments}
    };
}
} // namespace cfss::okx
