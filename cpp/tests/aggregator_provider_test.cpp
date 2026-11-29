#include "cfss/aggregator_provider.hpp"
#include <cassert>
#include <cmath>
#include <iostream>

using cfss::aggregator::json;

int main() {
    const json opt = {
        {"asOf","2026-11-30T00:00:00.000Z"},
        {"asset",{
            {"base","BTC"},{"assetClass","crypto"},{"price",90000.0},
            {"volume24hUsd",1000000000.0},{"openInterestUsd",5000000000.0},
            {"fundingRateHourly",0.00001},{"venueCount",3},
            {"venues",json::array({
                {{"venue","binance"}},{{"venue","okx"}},{{"venue","hyperliquid"}}
            })}
        }}
    };
    const auto parsed_opt = cfss::aggregator::parse_optimistfi_asset(opt,"BTC");
    assert(parsed_opt.base == "BTC");
    assert(parsed_opt.venue_count == 3);
    assert(parsed_opt.venues.size() == 3);
    assert(std::abs(parsed_opt.price - 90000.0) < 1e-9);

    const std::int64_t day = 86400000;
    json oi_daily = json::array();
    json funding_series = json::array();
    for (int i=0;i<31;++i) {
        oi_daily.push_back(json::array({1700000000000LL + static_cast<std::int64_t>(i)*day, 1000.0+i}));
        funding_series.push_back(json::array({1700000000000LL + static_cast<std::int64_t>(i)*day, 0.0001}));
    }
    const json ml = {
        {"base","BTC"},{"updatedMs",1700000000000LL},
        {"oi",{
            {"daily",oi_daily},{"hourly",json::array()},
            {"byExchange",json::array({{{"exchange","binance-futures"}},{{"exchange","okx-swap"}}})}
        }},
        {"funding",{
            {"history",{{"binance",funding_series}}},
            {"byExchange",json::array({{{"exchange","binance"},{"rate",0.0001},{"intervalHours",8}}})}
        }}
    };
    const auto parsed_ml = cfss::aggregator::parse_marketlight_derivatives(ml,"BTC");
    assert(parsed_ml.oi_daily_points == 31);
    assert(parsed_ml.oi_daily_days > 29.0);
    assert(parsed_ml.funding_history_points == 31);
    assert(parsed_ml.funding_history_days > 29.0);
    assert(parsed_ml.venues.size() == 2);
    assert(cfss::aggregator::venue_overlap_count(parsed_opt,parsed_ml) == 2);

    bool rejected = false;
    try {
        auto bad = opt;
        bad["asset"]["assetClass"] = "spot";
        (void)cfss::aggregator::parse_optimistfi_asset(bad,"BTC");
    } catch (...) { rejected = true; }
    assert(rejected);

    std::cout << "aggregator_provider_tests: PASS\n";
    return 0;
}
