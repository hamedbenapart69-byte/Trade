#include "cfss/analytical_core.hpp"
#include "cfss/analytical_observations.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr std::int64_t kIntervalMs = 60LL * 60LL * 1000LL;

std::optional<std::int64_t> parse_utc_ms(const std::string& value) {
    std::tm tm{};
    std::istringstream input(value);
    input >> std::get_time(&tm, "%Y-%m-%dT%H:%M:%SZ");
    if (input.fail()) return std::nullopt;
    const std::time_t seconds = ::timegm(&tm);
    if (seconds < 0) return std::nullopt;
    return static_cast<std::int64_t>(seconds) * 1000LL;
}

std::vector<cfss::analytical::Bar> extract_bars(
    const nlohmann::json& instrument, std::int64_t as_of_ms) {
    std::vector<cfss::analytical::Bar> bars;
    for (const auto& candle : instrument.at("candles")) {
        if (!candle.value("closed", false)) continue;
        const std::int64_t open_ms = candle.at("timestamp_ms").get<std::int64_t>();
        const auto retrieved = parse_utc_ms(candle.at("retrieved_at_utc").get<std::string>());
        if (!retrieved) throw std::runtime_error("INVALID_RETRIEVED_AT_UTC");
        const std::int64_t close_ms = open_ms + kIntervalMs;
        const std::int64_t available_at = std::max(close_ms, *retrieved);
        if (available_at > as_of_ms) continue;
        const double volume = candle.value("volume_base", candle.at("volume").get<double>());
        bars.push_back({
            open_ms, available_at,
            candle.at("open").get<double>(),
            candle.at("high").get<double>(),
            candle.at("low").get<double>(),
            candle.at("close").get<double>(),
            volume
        });
    }
    std::sort(bars.begin(), bars.end(), [](const auto& a, const auto& b) {
        return a.open_ms < b.open_ms;
    });
    return bars;
}

void run_asset(const nlohmann::json& root, const std::string& base,
               std::int64_t as_of_ms, const std::filesystem::path& output_dir) {
    const auto& instruments = root.at("instruments");
    const auto it = std::find_if(instruments.begin(), instruments.end(), [&](const auto& x) {
        return x.value("base", "") == base &&
               x.value("quote", "") == "USDT" &&
               x.value("timeframe", "") == "1h" &&
               x.value("contract_type", "") == "linear_perpetual";
    });
    if (it == instruments.end()) throw std::runtime_error("INSTRUMENT_NOT_FOUND_" + base);
    auto bars = extract_bars(*it, as_of_ms);
    cfss::analytical::Params core_params;
    core_params.interval_ms = kIntervalMs;
    const auto core = cfss::analytical::analyze(bars, as_of_ms, core_params);
    if (core.data_status != "OK") throw std::runtime_error(base + "_CORE_" + core.data_status + "_" + core.data_error);
    const auto observations = cfss::analytical::v02::analyze(
        bars, core, as_of_ms, cfss::analytical::v02::Params{}, core_params);
    if (observations.data_status != "OK")
        throw std::runtime_error(base + "_OBSERVATIONS_" + observations.data_status + "_" + observations.data_error);

    const std::string symbol = base + "USDT";
    const auto output = output_dir / (symbol + ".analytical-observations.v1.json");
    std::ofstream stream(output);
    if (!stream) throw std::runtime_error("OUTPUT_OPEN_FAILED_" + symbol);
    stream << cfss::analytical::v02::to_json(observations, core, symbol, "1h").dump(2) << '\n';
    if (!stream) throw std::runtime_error("OUTPUT_WRITE_FAILED_" + symbol);

    std::cout << "REAL_SAMPLE_OK symbol=" << symbol
              << " bars=" << observations.bars_used
              << " swings=" << core.swings.size()
              << " chart_patterns=" << observations.chart_patterns.size()
              << " price_action=" << observations.price_action.size()
              << " bullish_groups=" << cfss::analytical::independent_group_counts(observations.fused_evidence).first
              << " bearish_groups=" << cfss::analytical::independent_group_counts(observations.fused_evidence).second
              << " calibration=NOT_CALIBRATED actionable=false"
              << " fingerprint=" << observations.input_fingerprint << '\n';
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: analytical_observations_probe <l1-market-data.json> <output-dir>\n";
        return 2;
    }
    try {
        std::ifstream input(argv[1]);
        if (!input) throw std::runtime_error("L1_INPUT_OPEN_FAILED");
        nlohmann::json root;
        input >> root;
        const auto now = std::chrono::system_clock::now().time_since_epoch();
        const auto as_of_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
        const std::filesystem::path output_dir(argv[2]);
        std::filesystem::create_directories(output_dir);
        run_asset(root, "BTC", as_of_ms, output_dir);
        run_asset(root, "ETH", as_of_ms, output_dir);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "ANALYTICAL_OBSERVATIONS_PROBE_FAILED: " << e.what() << '\n';
        return 1;
    }
}
