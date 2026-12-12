#include "cfss/coinalyze_provider.hpp"

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream>
#include <string>

namespace {
using json = nlohmann::json;

std::string utc_now() {
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
    gmtime_r(&time, &tm);
    std::ostringstream out;
    out << std::put_time(&tm, "%Y-%m-%dT%H:%M:%SZ");
    return out.str();
}

json base_report(const std::string& status) {
    return {
        {"schema_version", "1.0.0"},
        {"artifact_type", "cfss_coinalyze_candidate_probe_v1"},
        {"provider_id", "coinalyze"},
        {"observed_at_utc", utc_now()},
        {"status", status},
        {"api_key_present", false},
        {"universe_freeze_status", "NOT_VERIFIED"},
        {"key_material_exposed", false},
        {"read_only", true},
        {"trading_enabled", false},
        {"production_eligible", false},
        {"license_status", "NOT_VERIFIED"},
        {"geography_status", "NOT_VERIFIED"},
        {"underlying_constituent_independence", "NOT_VERIFIED"},
        {"rate_limit", {
            {"calls_per_minute", 40},
            {"max_symbols_per_request", 20},
            {"per_symbol_cost", 1},
            {"retry_after_header_honoured", true}
        }},
        {"history_retention", {
            {"intraday_points_min", 1500},
            {"intraday_points_max", 2000},
            {"intraday_old_data_deleted_daily", true},
            {"daily_history_old_data_deleted", false}
        }},
        {"available_fields_scope", "API_ENDPOINT_CAPABILITY_ONLY; market flags must be checked per contract"},
        {"available_fields", json::array({
            "OPEN_INTEREST", "FUNDING_RATE", "PREDICTED_FUNDING_RATE",
            "LIQUIDATION_HISTORY", "LONG_SHORT_RATIO", "OHLCV",
            "BUY_SELL_VOLUME", "BUY_SELL_TRADE_COUNTS"
        })},
        {"exchanges", json::array()},
        {"asset_coverage", json::array()},
        {"market_candidates", json::array()},
        {"errors", json::array()}
    };
}

void write_report(const std::filesystem::path& path, const json& report) {
    if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path());
    const auto temp = path.string() + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) throw std::runtime_error("probe_output_open_failed");
        out << report.dump(2) << '\n';
        out.flush();
        if (!out) throw std::runtime_error("probe_output_write_failed");
    }
    std::filesystem::rename(temp, path);
}

std::string load_universe_freeze_status(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("universe_file_missing");
    const auto universe = json::parse(in);
    if (!universe.is_object() || !universe.contains("selection_freeze") ||
        !universe.at("selection_freeze").is_object() ||
        !universe.at("selection_freeze").contains("status") ||
        !universe.at("selection_freeze").at("status").is_string())
        return "NOT_VERIFIED";
    return universe.at("selection_freeze").at("status").get<std::string>();
}

std::set<std::string> load_base_assets(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("universe_file_missing");
    const auto universe = json::parse(in);
    if (!universe.is_object() || !universe.contains("symbols") ||
        !universe.at("symbols").is_array() || universe.at("symbols").size() != 9U)
        throw std::runtime_error("universe_schema_invalid");
    std::set<std::string> assets;
    for (const auto& value : universe.at("symbols")) {
        if (!value.is_string()) throw std::runtime_error("universe_symbol_type_invalid");
        const auto symbol = value.get<std::string>();
        if (symbol.size() <= 4U || symbol.substr(symbol.size() - 4U) != "USDT")
            throw std::runtime_error("universe_symbol_not_usdt");
        assets.insert(symbol.substr(0U, symbol.size() - 4U));
    }
    if (assets.size() != 9U || !assets.contains("BTC"))
        throw std::runtime_error("universe_not_exactly_nine_unique_assets");
    return assets;
}
} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path output = argc > 1
        ? std::filesystem::path{argv[1]}
        : std::filesystem::path{"artifacts/coinalyze-candidate-probe.v1.json"};
    const char* key = std::getenv("COINALYZE_API_KEY");
    if (!key || std::string{key}.empty()) {
        auto report = base_report("SKIPPED_SECRET_MISSING");
        write_report(output, report);
        std::cout << "COINALYZE_PROBE=SKIPPED_SECRET_MISSING\n";
        return 0;
    }

    auto report = base_report("PROBE_FAILED");
    report["api_key_present"] = true;
    try {
        const auto base_assets = load_base_assets("config/universe.json");
        report["universe_freeze_status"] = load_universe_freeze_status("config/universe.json");
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
            throw std::runtime_error("curl_global_init_failed");
        try {
            cfss::coinalyze::Client client{std::string{key}};
            const auto exchanges = client.exchanges();
            const auto exchange_markets = client.future_markets();
            if (!exchanges.is_array()) throw std::runtime_error("exchanges_response_invalid");

            const auto markets = cfss::coinalyze::parse_future_markets(exchange_markets);
            const auto candidates = cfss::coinalyze::filter_linear_usdt_perpetuals(markets, base_assets);
            std::set<std::string> exchange_codes;
            for (const auto& item : exchanges) {
                if (!item.is_object()) continue;
                const auto code = item.value("code", std::string{});
                const auto name = item.value("name", std::string{});
                if (code.empty()) continue;
                exchange_codes.insert(code);
                report["exchanges"].push_back({{"code", code}, {"name", name}});
            }

            std::size_t covered_assets = 0U;
            for (const auto& base : base_assets) {
                std::size_t market_count = 0U;
                json asset_row{{"base_asset", base}, {"market_count", 0}, {"exchange_codes", json::array()}};
                std::set<std::string> codes;
                for (const auto& market : candidates) {
                    if (market.base_asset != base) continue;
                    ++market_count;
                    codes.insert(market.exchange);
                }
                asset_row["market_count"] = market_count;
                for (const auto& code : codes) asset_row["exchange_codes"].push_back(code);
                if (!codes.empty()) ++covered_assets;
                report["asset_coverage"].push_back(std::move(asset_row));
            }

            for (const auto& market : candidates) {
                report["market_candidates"].push_back({
                    {"symbol", market.symbol},
                    {"exchange", market.exchange},
                    {"symbol_on_exchange", market.symbol_on_exchange},
                    {"base_asset", market.base_asset},
                    {"quote_asset", market.quote_asset},
                    {"is_perpetual", market.is_perpetual},
                    {"margined", market.margined},
                    {"oi_lq_vol_denominated_in", market.oi_lq_vol_denominated_in},
                    {"has_ohlcv_data", market.has_ohlcv_data},
                    {"has_buy_sell_data", market.has_buy_sell_data},
                    {"has_long_short_ratio_data", market.has_long_short_ratio_data}
                });
            }

            report["status"] = covered_assets == base_assets.size()
                ? "LIVE_MARKET_COVERAGE_PROBED" : "PARTIAL_MARKET_COVERAGE";
            report["covered_assets"] = covered_assets;
            report["target_assets"] = base_assets.size();
            report["market_candidate_count"] = candidates.size();
            report["exchange_count"] = exchange_codes.size();
            report["source_note"] =
                "Metadata probe only. No derivatives history is promoted into production. "
                "Provider terms, geography and underlying exchange constituent independence remain unverified.";
            curl_global_cleanup();
        } catch (...) {
            curl_global_cleanup();
            throw;
        }
    } catch (const std::exception& error) {
        report["errors"].push_back(error.what());
        write_report(output, report);
        std::cerr << "COINALYZE_PROBE=FAILED reason=" << error.what() << '\n';
        return 1;
    }

    write_report(output, report);
    std::cout << "COINALYZE_PROBE=" << report.at("status").get<std::string>()
              << " assets=" << report.at("covered_assets")
              << "/" << report.at("target_assets")
              << " markets=" << report.at("market_candidate_count") << '\n';
    return 0;
}
