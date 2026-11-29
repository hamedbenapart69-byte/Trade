#include "cfss/aggregator_provider.hpp"
#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <vector>

namespace {
using json = nlohmann::json;
struct HttpResult { long status{0}; CURLcode transport{CURLE_FAILED_INIT}; std::string body; };

std::size_t write_body(char* data, std::size_t size, std::size_t count, void* context) {
    if (!context || (size != 0U && count > static_cast<std::size_t>(-1) / size)) return 0U;
    const auto bytes = size * count;
    static_cast<std::string*>(context)->append(data, bytes);
    return bytes;
}

HttpResult get_json(const std::string& url) {
    static std::once_flag init_flag;
    std::call_once(init_flag, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
    HttpResult out;
    CURL* curl = curl_easy_init();
    if (!curl) throw std::runtime_error("curl_init_failed");
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_body);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &out.body);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 25L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "Trade-Aggregator-Probe/1.0");
    out.transport = curl_easy_perform(curl);
    if (out.transport == CURLE_OK) curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &out.status);
    curl_easy_cleanup(curl);
    if (out.transport != CURLE_OK) throw std::runtime_error(std::string("http_transport:") + curl_easy_strerror(out.transport));
    if (out.status != 200) throw std::runtime_error("http_status_" + std::to_string(out.status) + ":" + url);
    return out;
}

std::int64_t now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

void write_json(const std::filesystem::path& path, const json& value) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("artifact_open_failed");
    out << value.dump(2) << "\n";
    if (!out.good()) throw std::runtime_error("artifact_write_failed");
}
}

int main() {
    const std::vector<std::string> bases = {
        "BTC","ETH","SOL","BNB","XRP","DOGE","ADA","LINK","AVAX"
    };
    json report = {
        {"schema_version","1.0.0"},
        {"run_timestamp_utc_ms", now_ms()},
        {"required_bases", bases},
        {"providers", json::object()},
        {"assets", json::array()},
        {"data_attribution", "Marketlight public derivatives API — CC BY 4.0; attribution required"},
        {"limitations", {
            {"historical_ohlcv_from_optimistfi","UNAVAILABLE_CRYPTO_HISTORY_NOT_IN_PUBLIC_DATASET"},
            {"historical_ohlcv_from_marketlight_api","NOT_EXPOSED_IN_DOCUMENTED_PUBLIC_API"},
            {"optimistfi_terms","NOT_VERIFIED_NO_PUBLIC_TERMS_OR_DATA_LICENSE_CONFIRMED"},
            {"production_use","NOT_APPROVED_BY_THIS_TECHNICAL_PROBE"}
        }}
    };

    bool requests_ok = true;
    int optimistfi_assets = 0;
    int marketlight_assets = 0;
    int complete_assets = 0;
    json optimistfi_status = {{"provider","OptimistFi"},{"endpoint","/api/perps/assets/{base}"},{"status","PASS_TECHNICAL_ONLY"}};
    json marketlight_status = {{"provider","Marketlight"},{"endpoint","/api/public/derivatives?base={base}"},{"status","PASS_TECHNICAL_ONLY"}};

    for (const auto& base : bases) {
        json asset_report = {{"base",base}};
        try {
            const auto opt_http = get_json("https://optimistfi.com/api/perps/assets/" + base);
            const auto opt = cfss::aggregator::parse_optimistfi_asset(json::parse(opt_http.body), base);
            ++optimistfi_assets;
            asset_report["optimistfi"] = {
                {"as_of",opt.as_of},{"price",opt.price},{"volume24h_usd",opt.volume_24h_usd},
                {"open_interest_usd",opt.open_interest_usd},{"funding_rate_hourly",opt.funding_rate_hourly},
                {"venue_count",opt.venue_count},{"venues",opt.venues}
            };
            const auto ml_http = get_json("https://marketlight.ai/api/public/derivatives?base=" + base);
            const auto ml_payload = json::parse(ml_http.body);
            const auto ml = cfss::aggregator::parse_marketlight_derivatives(ml_payload, base);
            const auto overlap = cfss::aggregator::venue_overlap_count(opt, ml);
            const bool oi_daily_30d_met = ml.oi_daily_days >= 30.0 && ml.oi_daily_points >= 31;
            const bool funding_history_30d_met = ml.funding_history_days >= 30.0 &&
                                                 ml.funding_history_points >= 90;
            const bool oi_hourly_30d_met = ml.oi_hourly_days >= 30.0;
            const bool ml_coverage_ok = oi_daily_30d_met && funding_history_30d_met;
            const bool overlap_ok = overlap >= 2;
            if (oi_daily_30d_met) ++marketlight_assets;
            asset_report["marketlight"] = {
                {"updated_ms",ml.updated_ms},
                {"oi_daily_points",ml.oi_daily_points},{"oi_daily_coverage_days",ml.oi_daily_days},
                {"oi_hourly_points",ml.oi_hourly_points},{"oi_hourly_coverage_days",ml.oi_hourly_days},
                {"funding_history_points_max_exchange",ml.funding_history_points},
                {"funding_history_coverage_days_max_exchange",ml.funding_history_days},
                {"oi_daily_30d_met",oi_daily_30d_met},
                {"oi_hourly_30d_met",oi_hourly_30d_met},
                {"funding_history_30d_met",funding_history_30d_met},
                {"venues",ml.venues}
            };
            asset_report["marketlight_raw_derivatives"] = {
                {"oi", ml_payload.value("oi", json::object())},
                {"funding", ml_payload.value("funding", json::object())}
            };
            asset_report["cross_source"] = {
                {"overlapping_venues",overlap},{"minimum_overlap_met",overlap_ok},
                {"marketlight_30d_daily_oi_coverage_met",oi_daily_30d_met},
                {"marketlight_30d_hourly_oi_coverage_met",oi_hourly_30d_met},
                {"marketlight_30d_funding_coverage_met",funding_history_30d_met},
                {"marketlight_required_coverage_met",ml_coverage_ok}
            };
            asset_report["status"] = (ml_coverage_ok && overlap_ok) ? "TECHNICAL_PASS" : "DEGRADED";
            if (ml_coverage_ok && overlap_ok) ++complete_assets;
        } catch (const std::exception& ex) {
            asset_report["status"] = "FAIL";
            asset_report["error"] = ex.what();
            requests_ok = false;
        }
        report["assets"].push_back(asset_report);
    }

    optimistfi_status["covered_assets"] = optimistfi_assets;
    optimistfi_status["required_assets"] = static_cast<int>(bases.size());
    optimistfi_status["status"] = optimistfi_assets == static_cast<int>(bases.size()) ? "TECHNICAL_PASS" : "DEGRADED";
    marketlight_status["covered_assets"] = marketlight_assets;
    marketlight_status["required_assets"] = static_cast<int>(bases.size());
    marketlight_status["status"] = complete_assets == static_cast<int>(bases.size()) ? "TECHNICAL_PASS" :
        (marketlight_assets == static_cast<int>(bases.size()) ? "DAILY_OI_PASS_FUNDING_COVERAGE_PARTIAL" : "DEGRADED");
    report["providers"]["optimistfi"] = optimistfi_status;
    report["providers"]["marketlight"] = marketlight_status;
    report["technical_status"] = complete_assets == static_cast<int>(bases.size()) ? "PASS" : "DEGRADED";
    report["production_eligibility"] = "NEEDS_TERMS_REVIEW_AND_FULL_OHLCV_SOURCE";
    write_json("artifacts/aggregator_provider_probe.json", report);

    std::cout << "TECHNICAL_STATUS=" << report["technical_status"].get<std::string>()
              << " COVERED_ASSETS=" << complete_assets << "/" << bases.size() << "\n";
    return requests_ok ? 0 : 2;
}
