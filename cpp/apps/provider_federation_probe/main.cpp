#include "cfss/atomic_file.hpp"
#include "cfss/hash.hpp"
#include "cfss/provider_federation.hpp"

#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdlib>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace {
using json = nlohmann::json;

struct HttpResponse {
    CURLcode transport{CURLE_FAILED_INIT};
    long status{0};
    std::string body;
};

std::size_t write_body(char* data, std::size_t size, std::size_t count, void* context) {
    if (context == nullptr || (size != 0U && count > static_cast<std::size_t>(-1) / size)) return 0U;
    const auto bytes = size * count;
    static_cast<std::string*>(context)->append(data, bytes);
    return bytes;
}

HttpResponse get(const std::string& url) {
    HttpResponse response;
    CURL* handle = curl_easy_init();
    if (handle == nullptr) throw std::runtime_error("curl_init_failed");
    curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, write_body);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, &response.body);
    curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(handle, CURLOPT_TIMEOUT, 25L);
    curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(handle, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(handle, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(handle, CURLOPT_USERAGENT, "CFSS-V21-Stage2-ProviderProbe/1.0");
    response.transport = curl_easy_perform(handle);
    if (response.transport == CURLE_OK) curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &response.status);
    curl_easy_cleanup(handle);
    return response;
}

std::int64_t now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

std::optional<std::int64_t> parse_iso_utc_ms(const std::string& value) {
    if (value.size() < 19U) return std::nullopt;
    std::tm parsed{};
    std::istringstream input(value.substr(0U, 19U));
    input >> std::get_time(&parsed, "%Y-%m-%dT%H:%M:%S");
    if (input.fail()) return std::nullopt;
    const auto seconds = timegm(&parsed);
    if (seconds < 0) return std::nullopt;
    std::int64_t millis = 0;
    if (value.size() > 20U && value[19] == '.') {
        std::string fraction;
        for (std::size_t i = 20U; i < value.size() && fraction.size() < 3U; ++i) {
            if (value[i] < '0' || value[i] > '9') break;
            fraction.push_back(value[i]);
        }
        while (fraction.size() < 3U) fraction.push_back('0');
        if (!fraction.empty()) {
            try { millis = std::stoll(fraction); } catch (...) { millis = 0; }
        }
    }
    return static_cast<std::int64_t>(seconds) * 1000LL + millis;
}

std::optional<double> number(const json& value) {
    try {
        if (value.is_number()) {
            const double parsed = value.get<double>();
            if (std::isfinite(parsed)) return parsed;
        }
        if (value.is_string()) {
            const double parsed = std::stod(value.get<std::string>());
            if (std::isfinite(parsed)) return parsed;
        }
    } catch (...) {}
    return std::nullopt;
}

json make_asset_record(const json& asset, const std::string& provider_id,
                       std::int64_t retrieved_at_ms) {
    return {
        {"canonical_asset_id", asset.value("canonical_id", std::string{})},
        {"canonical_symbol", asset.value("base_symbol", std::string{})},
        {"provider_id", provider_id},
        {"provider_asset_id", nullptr},
        {"market_scope", "MARKET_WIDE_SPOT_AGGREGATE"},
        {"field", "price_usd"},
        {"value", nullptr},
        {"unit", "USD"},
        {"quote_currency", "USD"},
        {"interval", "ticker"},
        {"methodology_id", provider_id + "_spot_aggregate_v1"},
        {"history_start_ms", nullptr},
        {"history_end_ms", nullptr},
        {"event_timestamp_ms", nullptr},
        {"provider_timestamp_ms", nullptr},
        {"retrieved_at_ms", retrieved_at_ms},
        {"source_age_ms", nullptr},
        {"coverage_ratio", 0.0},
        {"missing_intervals", json::array()},
        {"duplicate_count", 0},
        {"quality_status", "NOT_VERIFIED"},
        {"data_class", "UNAVAILABLE"},
        {"license_status", "NOT_VERIFIED"},
        {"geography_status", "NOT_VERIFIED"},
        {"mapping_status", "NOT_TESTED"}
    };
}

json parse_coinpaprika(const HttpResponse& response, const json& assets,
                       std::int64_t retrieved_at_ms) {
    json probe = {
        {"provider_id","coinpaprika"},
        {"endpoint","https://api.coinpaprika.com/v1/tickers"},
        {"http_status",response.status},
        {"transport_status",curl_easy_strerror(response.transport)},
        {"response_sha256",cfss::sha256_hex(response.body)},
        {"request_count",1},
        {"access_tier","FREE_PERSONAL_ONLY"},
        {"account_required",false},
        {"monthly_call_limit",20000},
        {"published_max_update_interval_seconds",600},
        {"license_status","OWNER_REVIEW_REQUIRED_PERSONAL_USE_ONLY"},
        {"geography_status","NOT_VERIFIED"},
        {"attribution_required",true},
        {"production_eligible",false},
        {"records",json::array()}
    };

    json records = json::array();
    std::size_t valid_count = 0U;
    std::size_t fresh_count = 0U;
    if (response.transport == CURLE_OK && response.status == 200L) {
        json payload;
        try {
            payload = json::parse(response.body);
        } catch (const std::exception&) {
            probe["status"] = "SCHEMA_INVALID";
            probe["error_code"] = "coinpaprika_invalid_json";
            return probe;
        }
        if (!payload.is_array()) {
            probe["status"] = "SCHEMA_INVALID";
            probe["error_code"] = "coinpaprika_tickers_not_array";
        } else {
            for (const auto& asset : assets) {
                const auto base = asset.value("base_symbol", std::string{});
                const auto name = asset.value("canonical_name", std::string{});
                std::vector<json> matches;
                for (const auto& row : payload) {
                    if (row.is_object() && row.value("symbol", std::string{}) == base &&
                        row.value("name", std::string{}) == name) matches.push_back(row);
                }
                auto record = make_asset_record(asset,"coinpaprika",retrieved_at_ms);
                record["mapping_status"] = matches.empty() ? "NOT_FOUND" :
                    (matches.size() == 1U ? "MATCHED" : "AMBIGUOUS");
                if (matches.size() == 1U) {
                    const auto& row = matches.front();
                    const auto timestamp_text = row.value("last_updated", std::string{});
                    const auto timestamp_ms = parse_iso_utc_ms(timestamp_text);
                    const auto quotes = row.value("quotes",json::object()).value("USD",json::object());
                    const auto price = number(quotes.value("price",json{}));
                    const auto volume = number(quotes.value("volume_24h",json{}));
                    const auto market_cap = number(quotes.value("market_cap",json{}));
                    record["provider_asset_id"] = row.value("id",std::string{});
                    record["spot_volume_24h_usd"] = volume ? json(*volume) : json(nullptr);
                    record["market_cap_usd"] = market_cap ? json(*market_cap) : json(nullptr);
                    if (timestamp_ms) {
                        const auto age = retrieved_at_ms - *timestamp_ms;
                        record["event_timestamp_ms"] = *timestamp_ms;
                        record["provider_timestamp_ms"] = *timestamp_ms;
                        record["history_start_ms"] = *timestamp_ms;
                        record["history_end_ms"] = *timestamp_ms;
                        record["source_age_ms"] = age;
                        record["freshness_status"] = age >= 0 && age <= 600000LL ? "WITHIN_PUBLISHED_REFRESH" :
                            (age < 0 ? "FUTURE_TIMESTAMP" : "STALE");
                    } else {
                        record["freshness_status"] = "INVALID_TIMESTAMP";
                    }
                    if (price && *price > 0.0 && volume && *volume >= 0.0 &&
                        market_cap && *market_cap >= 0.0 && timestamp_ms) {
                        record["value"] = *price;
                        record["quality_status"] = "REAL_SINGLE_SOURCE";
                        record["data_class"] = "REAL";
                        record["coverage_ratio"] = 1.0;
                        ++valid_count;
                        if (record.value("freshness_status",std::string{}) == "WITHIN_PUBLISHED_REFRESH") ++fresh_count;
                    }
                }
                records.push_back(std::move(record));
            }
            probe["status"] = valid_count == assets.size() ? "LIVE_9_OF_9" : "PARTIAL";
        }
    } else {
        probe["status"] = "UNAVAILABLE";
        probe["error_code"] = "coinpaprika_http_or_transport_failure";
    }
    probe["valid_asset_count"] = valid_count;
    probe["fresh_asset_count"] = fresh_count;
    probe["records"] = records;
    return probe;
}

std::vector<json> cmc_rows(const json& payload) {
    std::vector<json> rows;
    if (!payload.is_object() || !payload.contains("data")) return rows;
    const auto& data = payload.at("data");
    if (data.is_array()) {
        for (const auto& item : data) if (item.is_object()) rows.push_back(item);
    } else if (data.is_object()) {
        for (auto it = data.begin(); it != data.end(); ++it) {
            if (it.value().is_array()) {
                for (const auto& item : it.value()) if (item.is_object()) rows.push_back(item);
            } else if (it.value().is_object()) {
                rows.push_back(it.value());
            }
        }
    }
    return rows;
}

json parse_cmc(const HttpResponse& response, const json& assets,
               std::int64_t retrieved_at_ms) {
    json probe = {
        {"provider_id","coinmarketcap_keyless"},
        {"endpoint","https://pro-api.coinmarketcap.com/public-api/v3/cryptocurrency/listings/latest?start=1&limit=5000&convert=USD"},
        {"http_status",response.status},
        {"transport_status",curl_easy_strerror(response.transport)},
        {"response_sha256",cfss::sha256_hex(response.body)},
        {"request_count",1},
        {"access_tier","KEYLESS_PUBLIC_LIMITED"},
        {"account_required",false},
        {"account_eligibility","NOT_APPLICABLE_TO_KEYLESS_ENDPOINT; BASIC_ACCOUNT_ELIGIBILITY_UNKNOWN"},
        {"usage_scope","PROTOTYPE_AND_ONE_OFF_EVALUATION"},
        {"license_status","NOT_VERIFIED"},
        {"geography_status","NOT_VERIFIED"},
        {"production_eligible",false},
        {"mandatory_dependency",false},
        {"records",json::array()}
    };

    json records = json::array();
    std::size_t valid_count = 0U;
    if (response.transport == CURLE_OK && response.status == 200L) {
        json payload;
        try {
            payload = json::parse(response.body);
        } catch (const std::exception&) {
            probe["status"] = "SCHEMA_INVALID_OPTIONAL";
            probe["error_code"] = "cmc_keyless_invalid_json";
            return probe;
        }
        const auto rows = cmc_rows(payload);
        if (rows.empty()) {
            probe["status"] = "SCHEMA_INVALID_OR_EMPTY";
            probe["error_code"] = "cmc_keyless_data_array_missing";
        } else {
            for (const auto& asset : assets) {
                const auto base = asset.value("base_symbol",std::string{});
                const auto name = asset.value("canonical_name",std::string{});
                std::vector<json> matches;
                for (const auto& row : rows) {
                    if (row.value("symbol",std::string{}) == base &&
                        row.value("name",std::string{}) == name) matches.push_back(row);
                }
                auto record = make_asset_record(asset,"coinmarketcap_keyless",retrieved_at_ms);
                record["mapping_status"] = matches.empty() ? "NOT_FOUND" :
                    (matches.size() == 1U ? "MATCHED" : "AMBIGUOUS");
                if (matches.size() == 1U) {
                    const auto& row = matches.front();
                    const auto quote = row.value("quote",json::object()).value("USD",json::object());
                    const auto price = number(quote.value("price",json{}));
                    const auto volume = number(quote.value("volume_24h",json{}));
                    const auto market_cap = number(quote.value("market_cap",json{}));
                    const auto timestamp = parse_iso_utc_ms(row.value("last_updated",std::string{}));
                    record["provider_asset_id"] = row.value("id",json(nullptr));
                    record["spot_volume_24h_usd"] = volume ? json(*volume) : json(nullptr);
                    record["market_cap_usd"] = market_cap ? json(*market_cap) : json(nullptr);
                    if (timestamp) {
                        record["event_timestamp_ms"] = *timestamp;
                        record["provider_timestamp_ms"] = *timestamp;
                        record["history_end_ms"] = *timestamp;
                        record["source_age_ms"] = retrieved_at_ms - *timestamp;
                        record["freshness_status"] = "OBSERVED_TIMESTAMP_ONLY_REFRESH_SLA_UNVERIFIED";
                    } else {
                        record["freshness_status"] = "SOURCE_TIMESTAMP_UNAVAILABLE";
                    }
                    if (price && *price > 0.0 && volume && *volume >= 0.0 &&
                        market_cap && *market_cap >= 0.0 && timestamp) {
                        record["value"] = *price;
                        record["quality_status"] = "REAL_SINGLE_SOURCE";
                        record["data_class"] = "REAL";
                        record["coverage_ratio"] = 1.0;
                        ++valid_count;
                    }
                }
                records.push_back(std::move(record));
            }
            probe["status"] = valid_count == assets.size() ? "LIVE_9_OF_9_DIAGNOSTIC_ONLY" : "PARTIAL_DIAGNOSTIC_ONLY";
        }
    } else {
        probe["status"] = "UNAVAILABLE_OPTIONAL";
        probe["error_code"] = "cmc_keyless_http_or_transport_failure";
    }
    probe["valid_asset_count"] = valid_count;
    probe["records"] = records;
    return probe;
}

json parse_coinmetrics(const HttpResponse& response, const json& assets,
                          std::int64_t retrieved_at_ms) {
    const std::string endpoint =
        "https://community-api.coinmetrics.io/v4/timeseries/asset-metrics?assets=btc,eth,sol,bnb,xrp,doge,ada,link,avax&metrics=ReferenceRateUSD&frequency=1m&limit_per_asset=2";
    json probe = {
        {"provider_id","coinmetrics_community"},
        {"endpoint",endpoint},
        {"http_status",response.status},
        {"transport_status",curl_easy_strerror(response.transport)},
        {"response_sha256",cfss::sha256_hex(response.body)},
        {"request_count",1},
        {"access_tier","COMMUNITY_FREE_NONCOMMERCIAL"},
        {"account_required",false},
        {"api_key_required",false},
        {"rate_limit","10 requests per 6 seconds per IP"},
        {"history_limit","last 24 hours for 1m/1h/1s community reference-rate data"},
        {"license_status","OWNER_CONFIRMATION_REQUIRED_CC_BY_NC_4_0"},
        {"geography_status","NOT_VERIFIED"},
        {"attribution_required",true},
        {"production_eligible",false},
        {"records",json::array()}
    };
    json records=json::array();
    std::size_t valid_count=0U;
    if (response.transport != CURLE_OK || response.status != 200L) {
        probe["status"]="UNAVAILABLE_OPTIONAL";
        probe["error_code"]="coinmetrics_community_http_or_transport_failure";
        probe["records"]=records;
        probe["valid_asset_count"]=0;
        return probe;
    }
    json payload;
    try { payload=json::parse(response.body); }
    catch (const std::exception&) {
        probe["status"]="SCHEMA_INVALID_OPTIONAL";
        probe["error_code"]="coinmetrics_community_invalid_json";
        probe["records"]=records;
        probe["valid_asset_count"]=0;
        return probe;
    }
    if (!payload.is_object() || !payload.contains("data") || !payload.at("data").is_array()) {
        probe["status"]="SCHEMA_INVALID_OPTIONAL";
        probe["error_code"]="coinmetrics_community_data_array_missing";
        probe["records"]=records;
        probe["valid_asset_count"]=0;
        return probe;
    }
    for (const auto& asset : assets) {
        const auto base=asset.value("base_symbol",std::string{});
        const std::string asset_id=[](std::string value) {
            std::transform(value.begin(),value.end(),value.begin(),
                [](unsigned char c){return static_cast<char>(std::tolower(c));});
            return value;
        }(base);
        std::vector<json> matches;
        for (const auto& row : payload.at("data")) {
            if (row.is_object() && row.value("asset",std::string{})==asset_id) matches.push_back(row);
        }
        auto record=make_asset_record(asset,"coinmetrics_community",retrieved_at_ms);
        record["market_scope"]="MARKET_WIDE_REFERENCE_RATE";
        record["methodology_id"]="coinmetrics_reference_rate_1m_v1";
        record["interval"]="1m";
        record["unit"]="USD";
        record["license_status"]="OWNER_CONFIRMATION_REQUIRED_CC_BY_NC_4_0";
        record["geography_status"]="NOT_VERIFIED";
        const json* selected_row=nullptr;
        std::int64_t selected_timestamp_ms=0;
        for(const auto& candidate:matches) {
            const auto candidate_ms=parse_iso_utc_ms(candidate.value("time",std::string{}));
            if(candidate_ms && *candidate_ms<=retrieved_at_ms && *candidate_ms>selected_timestamp_ms) {
                selected_row=&candidate;
                selected_timestamp_ms=*candidate_ms;
            }
        }
        record["provider_candidate_rows"]=matches.size();
        record["mapping_status"]=selected_row?"MATCHED":
            (matches.empty()?"NOT_FOUND":"NO_NON_FUTURE_REFERENCE_ROW");
        if(selected_row) {
            const auto& row=*selected_row;
            const auto timestamp=parse_iso_utc_ms(row.value("time",std::string{}));
            const auto price=number(row.value("ReferenceRateUSD",json{}));
            record["provider_asset_id"]=asset_id;
            if(timestamp && *timestamp<=retrieved_at_ms) {
                const auto age=retrieved_at_ms-*timestamp;
                record["event_timestamp_ms"]=*timestamp;
                record["provider_timestamp_ms"]=*timestamp;
                record["history_start_ms"]=*timestamp;
                record["history_end_ms"]=*timestamp;
                record["source_age_ms"]=age;
                record["freshness_status"]=age<=180000LL
                    ? "WITHIN_LOCAL_3_MINUTE_THRESHOLD" : "STALE";
            } else {
                record["freshness_status"]="FUTURE_TIMESTAMP";
            }
            if(price && *price>0.0 && timestamp && *timestamp<=retrieved_at_ms) {
                record["value"]=*price;
                record["quality_status"]="REAL_SINGLE_SOURCE";
                record["data_class"]="REAL";
                record["coverage_ratio"]=1.0;
                ++valid_count;
            }
        }
        records.push_back(std::move(record));
    }
    probe["status"]=valid_count==assets.size()?"LIVE_9_OF_9_REFERENCE_PRICE":"PARTIAL_REFERENCE_PRICE";
    probe["valid_asset_count"]=valid_count;
    probe["records"]=records;
    return probe;
}

json compare_references(const json& left_provider, const json& right_provider, std::int64_t now) {
    json comparisons=json::array();
    if(!left_provider.is_object() || !right_provider.is_object() ||
       !left_provider.contains("records") || !right_provider.contains("records") ||
       !left_provider.at("records").is_array() || !right_provider.at("records").is_array())
        return comparisons;
    std::map<std::string,json> right_by_symbol;
    for(const auto& record:right_provider.at("records"))
        right_by_symbol[record.value("canonical_symbol",std::string{})]=record;
    for(const auto& left:left_provider.at("records")) {
        const auto symbol=left.value("canonical_symbol",std::string{});
        if(!right_by_symbol.contains(symbol)) continue;
        const auto& right=right_by_symbol.at(symbol);
        const auto lp=number(left.value("value",json{}));
        const auto rp=number(right.value("value",json{}));
        const auto lt=left.value("event_timestamp_ms",std::int64_t{0});
        const auto rt=right.value("event_timestamp_ms",std::int64_t{0});
        if(!lp || !rp || *lp<=0.0 || *rp<=0.0 || lt<=0 || rt<=0) {
            comparisons.push_back({
                {"symbol",symbol},
                {"provider_pair",left_provider.value("provider_id",std::string{})+"__"+right_provider.value("provider_id",std::string{})},
                {"status","UNAVAILABLE"},
                {"deviation_pct",nullptr}
            });
            continue;
        }
        const double deviation=std::abs(*lp-*rp)/((std::abs(*lp)+std::abs(*rp))/2.0)*100.0;
        comparisons.push_back({
            {"symbol",symbol},
            {"provider_pair",left_provider.value("provider_id",std::string{})+"__"+right_provider.value("provider_id",std::string{})},
            {"status","DIAGNOSTIC_ONLY_NOT_CALIBRATED"},
            {"left_price_usd",*lp},
            {"right_price_usd",*rp},
            {"deviation_pct",deviation},
            {"timestamp_skew_ms",std::llabs(lt-rt)},
            {"left_age_ms",now-lt},
            {"right_age_ms",now-rt},
            {"fallback_equivalence","NOT_ESTABLISHED"},
            {"independence_status","NOT_VERIFIED"}
        });
    }
    return comparisons;
}

json read_json(const std::filesystem::path& path) {
    std::ifstream input(path,std::ios::binary);
    if (!input) throw std::runtime_error("cannot_open:" + path.string());
    return json::parse(std::string{std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>()});
}

json sanitize_provider_for_artifact(json provider) {
    if (provider.contains("records") && provider.at("records").is_array()) {
        provider["record_count"] = provider.at("records").size();
        provider.erase("records");
    }
    return provider;
}

json sanitize_comparisons_for_artifact(json comparisons) {
    if (!comparisons.is_array()) return json::array();
    for (auto& item : comparisons) {
        if (!item.is_object()) continue;
        item.erase("left_price_usd");
        item.erase("right_price_usd");
    }
    return comparisons;
}

void write_json(const std::filesystem::path& path, const json& value) {
    cfss::write_file_atomic(path,value.dump(2) + "\n",true);
}

} // namespace

int main(int argc, char** argv) {
    try {
        const std::filesystem::path universe_path = argc > 1 ? argv[1] : "config/universe.json";
        const std::filesystem::path output_dir = argc > 2 ? argv[2] : "artifacts";
        const std::filesystem::path provider_registry_path =
            argc > 3 ? argv[3] : "config/provider-registry.v1.json";
        const auto universe = read_json(universe_path);
        if (!universe.is_object() || universe.value("version",std::string{}) != "V21.1-PRODUCTION-9-V1" ||
            !universe.contains("assets") || !universe.at("assets").is_array() ||
            universe.at("assets").size() != 9U)
            throw std::runtime_error("exact_nine_owner_universe_required");

        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
            throw std::runtime_error("curl_global_init_failed");
        const auto retrieved_at = now_ms();

        const auto safe_parse = [](const std::string& provider_id, const auto& parser) -> json {
            try {
                auto parsed = parser();
                if (!parsed.is_object()) throw std::runtime_error("provider_parser_non_object_result");
                if (!parsed.contains("records") || !parsed.at("records").is_array())
                    parsed["records"] = json::array();
                return parsed;
            } catch (const std::exception& error) {
                return json{
                    {"provider_id",provider_id},
                    {"status","SCHEMA_INVALID_OPTIONAL"},
                    {"error_code","provider_parser_exception"},
                    {"parser_error",error.what()},
                    {"records",json::array()},
                    {"valid_asset_count",0},
                    {"production_eligible",false}
                };
            }
        };

        const auto paprika_response = get("https://api.coinpaprika.com/v1/tickers");
        auto paprika = safe_parse("coinpaprika",[&] {
            return parse_coinpaprika(paprika_response,universe.at("assets"),retrieved_at);
        });

        const auto cmc_response = get(
            "https://pro-api.coinmarketcap.com/public-api/v3/cryptocurrency/listings/latest?start=1&limit=5000&convert=USD");
        auto cmc = safe_parse("coinmarketcap_keyless",[&] {
            return parse_cmc(cmc_response,universe.at("assets"),now_ms());
        });

        const auto cm_response = get(
            "https://community-api.coinmetrics.io/v4/timeseries/asset-metrics?assets=btc,eth,sol,bnb,xrp,doge,ada,link,avax&metrics=ReferenceRateUSD&frequency=1m&limit_per_asset=1");
        auto coinmetrics = safe_parse("coinmetrics_community",[&] {
            return parse_coinmetrics(cm_response,universe.at("assets"),now_ms());
        });

        json registry = read_json(provider_registry_path);
        if (!registry.is_object() || !registry.contains("providers") ||
            !registry.at("providers").is_array() || !registry.contains("independence_assessments") ||
            !registry.at("independence_assessments").is_array() ||
            !registry.contains("owner_decisions") || !registry.at("owner_decisions").is_array()) {
            throw std::runtime_error("provider_registry_schema_invalid");
        }
        registry["artifact_type"] = "cfss_provider_capability_registry_v1";
        registry["checked_at_ms"] = retrieved_at;
        const auto apply_probe_registry_status = [&](json& probe) {
            const auto provider_id = probe.value("provider_id", std::string{});
            const json* provider = nullptr;
            for (const auto& row : registry.at("providers")) {
                if (row.is_object() && row.value("provider_id", std::string{}) == provider_id) {
                    provider = &row;
                    break;
                }
            }
            if (provider) {
                probe["license_status"] = provider->value("license_status", std::string{"NOT_VERIFIED"});
                probe["geography_status"] = provider->value("geography_status", std::string{"NOT_VERIFIED"});
                probe["registry_qualified"] =
                    cfss::federation::provider_is_qualified(registry, provider_id);
            }
            if (probe.contains("records") && probe.at("records").is_array()) {
                for (auto& record : probe["records"])
                    record = cfss::federation::apply_registry_qualification(record, registry);
            }
        };
        apply_probe_registry_status(paprika);
        apply_probe_registry_status(cmc);
        apply_probe_registry_status(coinmetrics);

        json comparisons=json::array();
        for(const auto& item:compare_references(paprika,cmc,now_ms())) comparisons.push_back(item);
        for(const auto& item:compare_references(paprika,coinmetrics,now_ms())) comparisons.push_back(item);

        const bool reference_pair_qualified =
            cfss::federation::independent_reference_pair_qualified(
                registry,"coinpaprika","coinmetrics_community");
        const std::string reference_independence_status = reference_pair_qualified
            ? "PROVIDER_PIPELINE_INDEPENDENCE_VERIFIED_OVERLAP_NOT_VERIFIED_STATISTICAL_NOT_CLAIMED"
            : "PROVIDER_PIPELINE_INDEPENDENCE_NOT_VERIFIED";
        for (auto& comparison : comparisons) {
            if (comparison.is_object() &&
                comparison.value("provider_pair",std::string{})=="coinpaprika__coinmetrics_community") {
                comparison["independence_status"] = reference_independence_status;
            }
        }
        json route_records = json::array();
        for (const auto& record : paprika.at("records")) route_records.push_back(record);
        for (const auto& record : coinmetrics.at("records")) route_records.push_back(record);
        // Evaluate freshness at the real routing instant: records are fetched sequentially, so a
        // probe-start timestamp would predate later retrievals and falsely fail retrieved<=now.
        const auto routing_now_ms = now_ms();
        json field_routing = json::array();
        std::size_t routes_selected = 0U;
        for (const auto& record : route_records) {
            auto contract = record;
            const auto preferred = record.value("provider_id", std::string{});
            contract["preferred_provider_id"] = preferred;
            const std::int64_t max_age_ms =
                preferred == "coinmetrics_community" ? 180000LL : 600000LL;
            const auto selected = cfss::federation::route_field(
                route_records, registry, contract, routing_now_ms, max_age_ms);
            const bool qualified = cfss::federation::provider_is_qualified(registry, preferred);
            const bool usable = cfss::federation::record_is_usable(record, routing_now_ms, max_age_ms);
            if (selected) ++routes_selected;
            field_routing.push_back({
                {"canonical_asset_id", record.value("canonical_asset_id", std::string{})},
                {"canonical_symbol", record.value("canonical_symbol", std::string{})},
                {"field", record.value("field", std::string{})},
                {"market_scope", record.value("market_scope", std::string{})},
                {"interval", record.value("interval", std::string{})},
                {"methodology_id", record.value("methodology_id", std::string{})},
                {"preferred_provider_id", preferred},
                {"selected_provider_id", selected ? json(selected->value("provider_id", std::string{})) : json(nullptr)},
                {"status", selected ? "ROUTED" : "UNAVAILABLE"},
                {"reason", selected ? "QUALIFIED_PROVIDER_SELECTED" :
                    (!qualified ? "PROVIDER_NOT_QUALIFIED" :
                     (!usable ? "RECORD_NOT_VERIFIED_REAL_OR_FRESH" :
                      "NO_VERIFIED_EQUIVALENT_INDEPENDENT_FALLBACK"))},
                {"provider_qualified", qualified},
                {"record_usable", usable},
                {"diagnostic", {
                    {"max_age_ms", max_age_ms},
                    {"event_age_ms", record.contains("event_timestamp_ms") && record.at("event_timestamp_ms").is_number_integer()
                        ? json(routing_now_ms - record.at("event_timestamp_ms").get<std::int64_t>()) : json(nullptr)},
                    {"retrieved_minus_event_ms", record.contains("retrieved_at_ms") && record.contains("event_timestamp_ms") &&
                        record.at("retrieved_at_ms").is_number_integer() && record.at("event_timestamp_ms").is_number_integer()
                        ? json(record.at("retrieved_at_ms").get<std::int64_t>() - record.at("event_timestamp_ms").get<std::int64_t>()) : json(nullptr)},
                    {"data_class", record.value("data_class", std::string{})},
                    {"quality_status", record.value("quality_status", std::string{})},
                    {"license_status", record.value("license_status", std::string{})},
                    {"geography_status", record.value("geography_status", std::string{})},
                    {"unit", record.value("unit", std::string{})},
                    {"interval", record.value("interval", std::string{})}
                }}
            });
        }
        const json field_routing_summary = {
            {"routing_contract", "FIELD_LEVEL_FAIL_CLOSED_V1"},
            {"records_evaluated", route_records.size()},
            {"routes_selected", routes_selected},
            {"routes_unavailable", route_records.size() - routes_selected},
            {"status", routes_selected == route_records.size() && !route_records.empty()
                ? "PASS" : "DEGRADED_NO_FULLY_QUALIFIED_FIELD_SOURCE"},
            {"signals_enabled", false},
            {"order_execution_enabled", false}
        };

        const json result = {
            {"schema_version","1.0.0"},
            {"artifact_type","cfss_stage2_provider_reference_probe_v1"},
            {"generated_at_ms",now_ms()},
            {"universe_version",universe.at("version")},
            {"universe_asset_count",universe.at("assets").size()},
            {"providers",json::array({sanitize_provider_for_artifact(paprika),
                                      sanitize_provider_for_artifact(cmc),
                                      sanitize_provider_for_artifact(coinmetrics)})},
            {"cross_source_comparisons",sanitize_comparisons_for_artifact(comparisons)},
            {"field_routing",field_routing},
            {"field_routing_summary",field_routing_summary},
            {"provider_capability_registry",registry},
            {"production_release_status", reference_pair_qualified
                ? "REFERENCE_PAIR_QUALIFIED_PENDING_LIVE_PIPELINE_VALIDATION"
                : "BLOCKED_REFERENCE_INDEPENDENCE_NOT_VERIFIED"},
            {"independent_reference_pair_qualified",reference_pair_qualified},
            {"reference_pair_independence_status",reference_independence_status},
            {"signals_enabled",false},
            {"order_execution_enabled",false}
        };
        std::filesystem::create_directories(output_dir);
        write_json(output_dir / "provider-reference-probe.v1.json",result);
        write_json(output_dir / "provider-capability-registry.v1.json",registry);
        curl_global_cleanup();

        std::cout << "STAGE2_PROVIDER_PROBE_COMPLETE"
                  << " coinpaprika=" << paprika.value("status",std::string{"UNKNOWN"})
                  << " cmc_keyless=" << cmc.value("status",std::string{"UNKNOWN"})
                  << " coinmetrics_community=" << coinmetrics.value("status",std::string{"UNKNOWN"})
                  << " cross_source_rows=" << comparisons.size()
                  << " reference_pair_qualified=" << (reference_pair_qualified ? 1 : 0)
                  << " signals_enabled=false\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "STAGE2_PROVIDER_PROBE_FAILED: " << error.what() << '\n';
        curl_global_cleanup();
        return EXIT_FAILURE;
    }
}
