#pragma once
// Coinalyze data-only adapter. No exchange account, order or trading capability.
#include <nlohmann/json.hpp>
#include <curl/curl.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <limits>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace cfss::coinalyze {

using json = nlohmann::json;

struct HttpResponse {
    long status{0};
    CURLcode transport{CURLE_FAILED_INIT};
    std::string body;
    std::string retry_after;
};

using Transport = std::function<HttpResponse(const std::string&, const std::string&)>;

inline std::size_t write_body(char* ptr, std::size_t size, std::size_t count, void* userdata) {
    const std::size_t bytes = size * count;
    static_cast<std::string*>(userdata)->append(ptr, bytes);
    return bytes;
}

inline std::size_t write_header(char* ptr, std::size_t size, std::size_t count, void* userdata) {
    const std::size_t bytes = size * count;
    std::string line(ptr, bytes);
    const auto colon = line.find(':');
    if (colon != std::string::npos) {
        std::string key = line.substr(0, colon);
        std::transform(key.begin(), key.end(), key.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        if (key == "retry-after") {
            auto* response = static_cast<HttpResponse*>(userdata);
            auto value = line.substr(colon + 1);
            const auto first = value.find_first_not_of(" \t\r\n");
            if (first != std::string::npos) {
                value = value.substr(first);
                const auto last = value.find_last_not_of(" \t\r\n");
                if (last != std::string::npos) value.resize(last + 1);
                response->retry_after = value;
            }
        }
    }
    return bytes;
}

inline HttpResponse http_get(const std::string& url, const std::string& api_key) {
    HttpResponse out;
    CURL* curl = curl_easy_init();
    if (!curl) throw std::runtime_error("coinalyze_curl_init_failed");
    curl_slist* headers = nullptr;
    const std::string key_header = "api_key: " + api_key;
    headers = curl_slist_append(headers, key_header.c_str());
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_body);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &out.body);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, write_header);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &out);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "CFSS-CXX20-CoinalyzeProbe/1.0");
    out.transport = curl_easy_perform(curl);
    if (out.transport == CURLE_OK) curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &out.status);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return out;
}

inline bool safe_symbol(const std::string& symbol) {
    return !symbol.empty() && std::all_of(symbol.begin(), symbol.end(), [](unsigned char ch) {
        return std::isalnum(ch) != 0 || ch == '_' || ch == '.' || ch == '-';
    });
}

inline std::string join_symbols(const std::vector<std::string>& symbols) {
    if (symbols.empty() || symbols.size() > 20U)
        throw std::invalid_argument("coinalyze_symbols_count_must_be_1_to_20");
    std::set<std::string> unique;
    std::string joined;
    for (const auto& symbol : symbols) {
        if (!safe_symbol(symbol) || !unique.insert(symbol).second)
            throw std::invalid_argument("coinalyze_symbol_invalid_or_duplicate");
        if (!joined.empty()) joined += ",";
        joined += symbol;
    }
    return joined;
}

inline bool valid_interval(const std::string& interval) {
    static const std::set<std::string> allowed{
        "1min", "5min", "15min", "30min", "1hour", "2hour",
        "4hour", "6hour", "12hour", "daily"
    };
    return allowed.contains(interval);
}

struct FutureMarket {
    std::string symbol;
    std::string exchange;
    std::string symbol_on_exchange;
    std::string base_asset;
    std::string quote_asset;
    bool is_perpetual{false};
    std::string margined;
    std::string oi_lq_vol_denominated_in;
    bool has_long_short_ratio_data{false};
    bool has_ohlcv_data{false};
    bool has_buy_sell_data{false};
};

enum class DataUnit { USD, PERCENT, BASE_ASSET, QUOTE_ASSET, CONTRACTS, UNKNOWN };

inline DataUnit data_unit_from_market(const std::string& value) {
    if (value == "BASE_ASSET") return DataUnit::BASE_ASSET;
    if (value == "QUOTE_ASSET") return DataUnit::QUOTE_ASSET;
    if (value == "CONTRACTS") return DataUnit::CONTRACTS;
    return DataUnit::UNKNOWN;
}

struct CurrentMetric {
    std::string symbol;
    double value{};
    std::int64_t update_ms{};
    DataUnit unit{DataUnit::UNKNOWN};
};

struct Candle {
    std::string symbol;
    std::int64_t time_ms{};
    double open{};
    double high{};
    double low{};
    double close{};
    DataUnit unit{DataUnit::UNKNOWN};
};

struct OhlcvCandle : Candle {
    DataUnit volume_unit{DataUnit::UNKNOWN};
    std::optional<double> volume;
    std::optional<double> buy_volume;
    std::optional<double> sell_volume;
    std::optional<double> total_trades;
    std::optional<double> buy_trades;
    std::optional<double> sell_trades;
};

struct LiquidationCandle {
    std::string symbol;
    std::int64_t time_ms{};
    DataUnit volume_unit{DataUnit::UNKNOWN};
    double long_liquidation_volume{};
    double short_liquidation_volume{};
};

struct LongShortCandle {
    std::string symbol;
    std::int64_t time_ms{};
    double ratio{};
    double long_percent{};
    double short_percent{};
};

inline double number(const json& row, const char* key) {
    if (!row.is_object() || !row.contains(key) || !row.at(key).is_number())
        throw std::runtime_error(std::string{"coinalyze_missing_numeric_field:"} + key);
    const double value = row.at(key).get<double>();
    if (!std::isfinite(value)) throw std::runtime_error(std::string{"coinalyze_non_finite_field:"} + key);
    return value;
}

inline std::int64_t timestamp_ms(const json& row, const char* key) {
    if (!row.is_object() || !row.contains(key) || !row.at(key).is_number_integer())
        throw std::runtime_error(std::string{"coinalyze_missing_timestamp:"} + key);
    const auto seconds = row.at(key).get<std::int64_t>();
    if (seconds <= 0 || seconds > std::numeric_limits<std::int64_t>::max() / 1000LL)
        throw std::runtime_error("coinalyze_timestamp_out_of_range");
    return seconds * 1000LL;
}

inline std::vector<FutureMarket> parse_future_markets(const json& payload) {
    if (!payload.is_array()) throw std::runtime_error("coinalyze_future_markets_not_array");
    std::vector<FutureMarket> out;
    std::set<std::string> seen;
    for (const auto& row : payload) {
        if (!row.is_object()) continue;
        FutureMarket m;
        m.symbol = row.value("symbol", std::string{});
        m.exchange = row.value("exchange", std::string{});
        m.symbol_on_exchange = row.value("symbol_on_exchange", std::string{});
        m.base_asset = row.value("base_asset", std::string{});
        m.quote_asset = row.value("quote_asset", std::string{});
        m.is_perpetual = row.value("is_perpetual", false);
        m.margined = row.value("margined", std::string{});
        m.oi_lq_vol_denominated_in = row.value("oi_lq_vol_denominated_in", std::string{});
        m.has_long_short_ratio_data = row.value("has_long_short_ratio_data", false);
        m.has_ohlcv_data = row.value("has_ohlcv_data", false);
        m.has_buy_sell_data = row.value("has_buy_sell_data", false);
        if (!safe_symbol(m.symbol) || m.exchange.empty() || m.base_asset.empty() ||
            m.quote_asset.empty() || !seen.insert(m.symbol).second)
            continue;
        out.push_back(std::move(m));
    }
    return out;
}

inline std::vector<FutureMarket> filter_linear_usdt_perpetuals(
    const std::vector<FutureMarket>& markets, const std::set<std::string>& base_assets) {
    std::vector<FutureMarket> out;
    for (const auto& market : markets) {
        if (base_assets.contains(market.base_asset) && market.quote_asset == "USDT" &&
            market.is_perpetual && market.margined == "STABLE" && market.has_ohlcv_data)
            out.push_back(market);
    }
    std::sort(out.begin(), out.end(), [](const FutureMarket& a, const FutureMarket& b) {
        if (a.base_asset != b.base_asset) return a.base_asset < b.base_asset;
        if (a.exchange != b.exchange) return a.exchange < b.exchange;
        return a.symbol < b.symbol;
    });
    return out;
}

inline std::vector<CurrentMetric> parse_current_metrics(const json& payload, DataUnit unit) {
    if (!payload.is_array()) throw std::runtime_error("coinalyze_metrics_not_array");
    std::vector<CurrentMetric> out;
    std::set<std::string> seen;
    for (const auto& row : payload) {
        if (!row.is_object()) continue;
        CurrentMetric metric;
        metric.symbol = row.value("symbol", std::string{});
        metric.value = number(row, "value");
        metric.unit = unit;
        if (!row.contains("update") || !row.at("update").is_number_integer())
            throw std::runtime_error("coinalyze_metric_update_missing");
        metric.update_ms = row.at("update").get<std::int64_t>();
        if (!safe_symbol(metric.symbol) || metric.update_ms <= 0 ||
            !seen.insert(metric.symbol).second)
            throw std::runtime_error("coinalyze_metric_identity_invalid");
        out.push_back(std::move(metric));
    }
    return out;
}

inline std::vector<Candle> parse_candlestick_history(const json& payload, DataUnit unit) {
    if (!payload.is_array()) throw std::runtime_error("coinalyze_history_not_array");
    std::vector<Candle> out;
    for (const auto& market : payload) {
        if (!market.is_object() || !market.contains("history") || !market.at("history").is_array())
            throw std::runtime_error("coinalyze_history_shape_invalid");
        const auto symbol = market.value("symbol", std::string{});
        if (!safe_symbol(symbol)) throw std::runtime_error("coinalyze_history_symbol_invalid");
        std::int64_t previous_time = 0;
        for (const auto& row : market.at("history")) {
            Candle c;
            c.symbol = symbol;
            c.unit = unit;
            c.time_ms = timestamp_ms(row, "t");
            if (c.time_ms <= previous_time) throw std::runtime_error("coinalyze_history_not_ascending");
            previous_time = c.time_ms;
            c.open = number(row, "o"); c.high = number(row, "h");
            c.low = number(row, "l"); c.close = number(row, "c");
            if (c.high < std::max(c.open, c.close) || c.low > std::min(c.open, c.close) ||
                c.high < c.low) throw std::runtime_error("coinalyze_invalid_ohlc");
            out.push_back(c);
        }
    }
    return out;
}

inline std::vector<OhlcvCandle> parse_ohlcv_history(const json& payload, DataUnit volume_unit) {
    if (!payload.is_array()) throw std::runtime_error("coinalyze_ohlcv_not_array");
    std::vector<OhlcvCandle> out;
    for (const auto& market : payload) {
        if (!market.is_object() || !market.contains("history") || !market.at("history").is_array())
            throw std::runtime_error("coinalyze_ohlcv_shape_invalid");
        const auto symbol = market.value("symbol", std::string{});
        if (!safe_symbol(symbol)) throw std::runtime_error("coinalyze_ohlcv_symbol_invalid");
        std::int64_t previous_time = 0;
        for (const auto& row : market.at("history")) {
            OhlcvCandle c;
            c.symbol = symbol;
            c.volume_unit = volume_unit;
            c.time_ms = timestamp_ms(row, "t");
            if (c.time_ms <= previous_time) throw std::runtime_error("coinalyze_ohlcv_not_ascending");
            previous_time = c.time_ms;
            c.open = number(row, "o"); c.high = number(row, "h");
            c.low = number(row, "l"); c.close = number(row, "c");
            if (c.high < std::max(c.open, c.close) || c.low > std::min(c.open, c.close) ||
                c.high < c.low) throw std::runtime_error("coinalyze_invalid_ohlc");
            if (row.contains("v")) c.volume = number(row, "v");
            if (row.contains("bv")) c.buy_volume = number(row, "bv");
            if (row.contains("tx")) c.total_trades = number(row, "tx");
            if (row.contains("btx")) c.buy_trades = number(row, "btx");
            if (c.volume && c.buy_volume) {
                if (*c.volume < 0.0 || *c.buy_volume < 0.0 || *c.buy_volume > *c.volume)
                    throw std::runtime_error("coinalyze_buy_volume_out_of_range");
                c.sell_volume = *c.volume - *c.buy_volume;
            }
            if (c.total_trades && c.buy_trades) {
                if (*c.total_trades < 0.0 || *c.buy_trades < 0.0 || *c.buy_trades > *c.total_trades)
                    throw std::runtime_error("coinalyze_buy_trades_out_of_range");
                c.sell_trades = *c.total_trades - *c.buy_trades;
            }
            out.push_back(c);
        }
    }
    return out;
}

inline std::vector<LiquidationCandle> parse_liquidation_history(const json& payload, DataUnit volume_unit) {
    if (!payload.is_array()) throw std::runtime_error("coinalyze_liquidation_not_array");
    std::vector<LiquidationCandle> out;
    for (const auto& market : payload) {
        if (!market.is_object() || !market.contains("history") || !market.at("history").is_array())
            throw std::runtime_error("coinalyze_liquidation_shape_invalid");
        const auto symbol = market.value("symbol", std::string{});
        if (!safe_symbol(symbol)) throw std::runtime_error("coinalyze_liquidation_symbol_invalid");
        std::int64_t previous_time = 0;
        for (const auto& row : market.at("history")) {
            LiquidationCandle c;
            c.symbol = symbol;
            c.volume_unit = volume_unit;
            c.time_ms = timestamp_ms(row, "t");
            if (c.time_ms <= previous_time) throw std::runtime_error("coinalyze_liquidation_not_ascending");
            previous_time = c.time_ms;
            c.long_liquidation_volume = number(row, "l");
            c.short_liquidation_volume = number(row, "s");
            if (c.long_liquidation_volume < 0.0 || c.short_liquidation_volume < 0.0)
                throw std::runtime_error("coinalyze_negative_liquidation_volume");
            out.push_back(c);
        }
    }
    return out;
}

inline std::vector<LongShortCandle> parse_long_short_ratio_history(const json& payload) {
    if (!payload.is_array()) throw std::runtime_error("coinalyze_long_short_not_array");
    std::vector<LongShortCandle> out;
    for (const auto& market : payload) {
        if (!market.is_object() || !market.contains("history") || !market.at("history").is_array())
            throw std::runtime_error("coinalyze_long_short_shape_invalid");
        const auto symbol = market.value("symbol", std::string{});
        if (!safe_symbol(symbol)) throw std::runtime_error("coinalyze_long_short_symbol_invalid");
        std::int64_t previous_time = 0;
        for (const auto& row : market.at("history")) {
            LongShortCandle c;
            c.symbol = symbol;
            c.time_ms = timestamp_ms(row, "t");
            if (c.time_ms <= previous_time) throw std::runtime_error("coinalyze_long_short_not_ascending");
            previous_time = c.time_ms;
            c.ratio = number(row, "r");
            c.long_percent = number(row, "l");
            c.short_percent = number(row, "s");
            if (c.ratio <= 0.0 || c.long_percent < 0.0 || c.short_percent < 0.0 ||
                c.long_percent > 100.0 || c.short_percent > 100.0)
                throw std::runtime_error("coinalyze_long_short_value_invalid");
            out.push_back(c);
        }
    }
    return out;
}

class Client {
public:
    explicit Client(std::string api_key, Transport transport = http_get,
                    std::size_t calls_per_minute = 38U)
        : api_key_(std::move(api_key)), transport_(std::move(transport)),
          calls_per_minute_(calls_per_minute), window_start_(std::chrono::steady_clock::now()) {
        if (calls_per_minute_ == 0U || calls_per_minute_ > 40U)
            throw std::invalid_argument("coinalyze_rate_budget_must_be_1_to_40");
    }

    json exchanges() { return request("/exchanges", 1U); }
    json future_markets() { return request("/future-markets", 1U); }

    json open_interest(const std::vector<std::string>& symbols, bool convert_to_usd = true) {
        return request("/open-interest?symbols=" + join_symbols(symbols) +
                       (convert_to_usd ? "&convert_to_usd=true" : "&convert_to_usd=false"),
                       symbols.size());
    }
    json funding_rate(const std::vector<std::string>& symbols) {
        return request("/funding-rate?symbols=" + join_symbols(symbols), symbols.size());
    }
    json predicted_funding_rate(const std::vector<std::string>& symbols) {
        return request("/predicted-funding-rate?symbols=" + join_symbols(symbols), symbols.size());
    }

    json open_interest_history(const std::vector<std::string>& symbols, const std::string& interval,
                               std::int64_t from_s, std::int64_t to_s, bool convert_to_usd = true) {
        return history_request("/open-interest-history", symbols, interval, from_s, to_s,
                               convert_to_usd);
    }
    json funding_rate_history(const std::vector<std::string>& symbols, const std::string& interval,
                              std::int64_t from_s, std::int64_t to_s) {
        return history_request("/funding-rate-history", symbols, interval, from_s, to_s, std::nullopt);
    }
    json predicted_funding_rate_history(const std::vector<std::string>& symbols, const std::string& interval,
                                        std::int64_t from_s, std::int64_t to_s) {
        return history_request("/predicted-funding-rate-history", symbols, interval, from_s, to_s, std::nullopt);
    }
    json liquidation_history(const std::vector<std::string>& symbols, const std::string& interval,
                             std::int64_t from_s, std::int64_t to_s, bool convert_to_usd = true) {
        return history_request("/liquidation-history", symbols, interval, from_s, to_s,
                               convert_to_usd);
    }
    json long_short_ratio_history(const std::vector<std::string>& symbols, const std::string& interval,
                                  std::int64_t from_s, std::int64_t to_s) {
        return history_request("/long-short-ratio-history", symbols, interval, from_s, to_s, std::nullopt);
    }
    json ohlcv_history(const std::vector<std::string>& symbols, const std::string& interval,
                       std::int64_t from_s, std::int64_t to_s) {
        return history_request("/ohlcv-history", symbols, interval, from_s, to_s, std::nullopt);
    }

private:
    std::string api_key_;
    Transport transport_;
    std::size_t calls_per_minute_;
    std::size_t calls_used_{0U};
    std::chrono::steady_clock::time_point window_start_;

    void reserve(std::size_t cost) {
        if (cost == 0U || cost > 20U || cost > calls_per_minute_)
            throw std::invalid_argument("coinalyze_request_cost_invalid");
        auto now = std::chrono::steady_clock::now();
        if (now - window_start_ >= std::chrono::seconds(60)) {
            window_start_ = now;
            calls_used_ = 0U;
        }
        if (calls_used_ + cost > calls_per_minute_) {
            std::this_thread::sleep_until(window_start_ + std::chrono::seconds(60));
            window_start_ = std::chrono::steady_clock::now();
            calls_used_ = 0U;
        }
        calls_used_ += cost;
    }

    json request(const std::string& path, std::size_t cost) {
        if (api_key_.empty()) throw std::runtime_error("coinalyze_api_key_missing");
        std::string last_error = "coinalyze_request_failed";
        for (int attempt = 0; attempt < 3; ++attempt) {
            reserve(cost);
            const HttpResponse response = transport_("https://api.coinalyze.net/v1" + path, api_key_);
            if (response.transport == CURLE_OK && response.status == 200L) {
                try { return json::parse(response.body); }
                catch (const std::exception&) { throw std::runtime_error("coinalyze_json_parse_failed"); }
            }
            if (response.status == 401L) throw std::runtime_error("coinalyze_api_key_rejected");
            if (response.status == 429L) {
                int wait_seconds = 60;
                try { wait_seconds = std::max(1, std::stoi(response.retry_after)); }
                catch (const std::exception&) {}
                if (attempt + 1 < 3) std::this_thread::sleep_for(std::chrono::seconds(wait_seconds));
                last_error = "coinalyze_rate_limited";
                continue;
            }
            last_error = response.transport == CURLE_OK
                ? "coinalyze_http_status_" + std::to_string(response.status)
                : "coinalyze_transport_error";
            if (attempt + 1 < 3) std::this_thread::sleep_for(std::chrono::seconds(1 << attempt));
        }
        throw std::runtime_error(last_error);
    }

    json history_request(const std::string& endpoint, const std::vector<std::string>& symbols,
                         const std::string& interval, std::int64_t from_s, std::int64_t to_s,
                         std::optional<bool> convert_to_usd) {
        if (!valid_interval(interval) || from_s <= 0 || to_s < from_s)
            throw std::invalid_argument("coinalyze_history_range_or_interval_invalid");
        std::string path = endpoint + "?symbols=" + join_symbols(symbols) +
            "&interval=" + interval + "&from=" + std::to_string(from_s) +
            "&to=" + std::to_string(to_s);
        if (convert_to_usd) path += *convert_to_usd ? "&convert_to_usd=true" : "&convert_to_usd=false";
        return request(path, symbols.size());
    }
};

} // namespace cfss::coinalyze
