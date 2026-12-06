#include "cfss/c10_report.hpp"

#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

using json = nlohmann::json;

namespace {

std::int64_t now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

json read_json(const std::string& path) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("cannot open input: " + path);
    json value;
    input >> value;
    return value;
}

void write_json(const std::string& path, const json& value) {
    std::ofstream output(path);
    if (!output) throw std::runtime_error("cannot open output: " + path);
    output << value.dump(2) << '\n';
}

void require_valid(const cfss::c10::Report& report) {
    const auto errors = cfss::c10::validate_report(report);
    if (!errors.empty()) {
        std::string message = "C10 contract violations:";
        for (const auto& error : errors) message += " " + error;
        throw std::runtime_error(message);
    }
}

void make_sample(const std::string& output_path) {
    const std::vector<std::pair<std::string, std::string>> assets{
        {"BTC", "Bitcoin"}, {"ETH", "Ethereum"}, {"SOL", "Solana"},
        {"BNB", "BNB"}, {"XRP", "XRP"}, {"DOGE", "Dogecoin"},
        {"ADA", "Cardano"}, {"LINK", "Chainlink"}, {"AVAX", "Avalanche"}
    };

    json universe{{"version", "V21.1-PRODUCTION-9-V1"},
                  {"selection_freeze", {{"status", "NOT_VERIFIED"}}},
                  {"assets", json::array()}};
    json l1{{"instruments", json::array()}};
    json l2{{"artifact_type", "cfss_l2_status_v1"},
            {"run_id", "c10-sample"},
            {"instruments", json::array()}};

    for (const auto& [base, name] : assets) {
        const auto canonical_id = "cfss:asset:" + base;
        const auto symbol = base + "/USDT:USDT";
        universe["assets"].push_back({
            {"canonical_id", canonical_id}, {"canonical_name", name},
            {"base_symbol", base}, {"quote_symbol", "USDT"},
            {"symbol", base + "USDT"}
        });
        l1["instruments"].push_back({
            {"base", base}, {"quote", "USDT"}, {"settle", "USDT"},
            {"unified_symbol", symbol}, {"contract_type", "linear_perpetual"},
            {"timeframe", "1h"},
            {"availability", {{"ohlcv", "AVAILABLE"}, {"funding", "AVAILABLE"},
                              {"open_interest", "AVAILABLE"}}},
            {"coverage", {{"ohlcv_coverage_pct", 100.0},
                          {"funding_coverage_days", 29.6666666667},
                          {"open_interest_coverage_days", 29.9583333333},
                          {"funding_freshness_status", "FRESH"},
                          {"open_interest_freshness_status", "FRESH"}}},
            {"field_routing", json::array({
                {{"field", "perpetual_ohlcv"}, {"status", "ROUTED"}, {"selected_provider_id", "okx"}},
                {{"field", "funding_rate"}, {"status", "ROUTED"}, {"selected_provider_id", "okx"}},
                {{"field", "open_interest"}, {"status", "ROUTED"}, {"selected_provider_id", "okx"}}
            })}
        });
        l2["instruments"].push_back({
            {"instrument_id", base + "-USDT-SWAP"}, {"symbol", symbol},
            {"state", "NO_QUALIFIED_SETUP"}, {"reason_code", "NO_VALIDATED_STRATEGY"},
            {"provider_id", "okx"}, {"data_quality", "REAL"},
            {"confidence_status", "NOT_CALIBRATED"}, {"actionable", false},
            {"latest_candle_timestamp_ms", 1796554800000LL}
        });
    }

    const json gate{{"signals_enabled", false}, {"status", "BLOCKED_RESEARCH_NOT_VALIDATED"}};
    const auto report = cfss::c10::build_report_from_l2(
        universe, l1, l2, gate, "c10-sample", now_ms());
    require_valid(report);
    write_json(output_path, cfss::c10::to_json(report));
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 3 && std::string(argv[1]) == "--sample") {
            make_sample(argv[2]);
            std::cout << "C10_SAMPLE_SCHEMA_READY\n";
            return 0;
        }
        if (argc != 7) {
            std::cerr << "usage: c10_report_probe --sample <output.json>\n"
                      << "   or: c10_report_probe <l1.json> <l2.json> <universe.json> "
                         "<release-gate.json> <run-id> <output.json>\n";
            return 2;
        }

        const auto l1 = read_json(argv[1]);
        const auto l2 = read_json(argv[2]);
        const auto universe = read_json(argv[3]);
        const auto release_gate = read_json(argv[4]);
        const auto report = cfss::c10::build_report_from_l2(
            universe, l1, l2, release_gate, argv[5], now_ms());
        require_valid(report);
        write_json(argv[6], cfss::c10::to_json(report));
        std::cout << "C10_REPORT_VALID rows=" << report.rows.size()
                  << " data_status=" << report.data_status
                  << " actionable=" << report.actionable_signal_count << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
