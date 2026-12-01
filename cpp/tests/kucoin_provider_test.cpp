#include "cfss/kucoin_provider.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using cfss::kucoin::Contract;
using cfss::kucoin::json;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main() {
    try {
        const json contract_row = {
            {"symbol", "XBTUSDTM"},
            {"baseCurrency", "XBT"},
            {"quoteCurrency", "USDT"},
            {"settleCurrency", "USDT"},
            {"status", "Open"},
            {"isInverse", false},
            {"multiplier", "0.001"},
            {"tickSize", "0.1"},
            {"lotSize", "1"},
            {"turnoverOf24h", "123456789.25"},
            {"firstOpenDate", 1700000000000LL}
        };
        const auto parsed_contract = cfss::kucoin::parse_contract(contract_row);
        require(parsed_contract.has_value(), "valid linear USDT contract must parse");
        require(parsed_contract->base == "BTC", "XBT must normalize to BTC");
        require(parsed_contract->quote == "USDT", "quote currency must be preserved");
        require(parsed_contract->turnover_24h_quote == 123456789.25,
                "turnover must remain in quote units, not be mislabeled USD");
        require(parsed_contract->multiplier == 0.001, "contract multiplier must be preserved");

        auto inverse_row = contract_row;
        inverse_row["isInverse"] = true;
        require(!cfss::kucoin::parse_contract(inverse_row).has_value(),
                "inverse contract must be rejected by linear USDT adapter");

        Contract contract = *parsed_contract;
        const std::int64_t start = 3'600'000LL;
        const std::int64_t end = 10'800'000LL;
        const json candle_rows = json::array({
            json::array({3600000, "100", "105", "99", "104", "10", "1040"}),
            json::array({7200000, "104", "106", "103", "105", "11", "1155"}),
            json::array({7200000, "104", "107", "103", "106", "12", "1272"}),
            json::array({10800000, "105", "107", "104", "106", "1", "106"}),
            json::array({3600000, "0", "105", "99", "104", "10", "1040"}),
            json::array({7200000, "104", "102", "103", "105", "11", "1155"})
        });
        const auto candles = cfss::kucoin::parse_candle_rows(
            candle_rows, contract, start, end, "2026-12-01T00:00:00Z");
        require(candles.size() == 2U, "invalid, future and duplicate candle rows must not inflate coverage");
        require(candles[1]["close"].get<double>() == 106.0,
                "last valid duplicate timestamp must be retained");
        require(std::abs(candles[1]["volume_base"].get<double>() - 0.012) < 1e-12,
                "contract volume must normalize using the contract multiplier");
        require(candles[1]["volume_quote_currency"] == "USDT",
                "quote turnover must retain USDT denomination");

        const json funding_rows = json::array({
            {{"timepoint", 3600000}, {"fundingRate", "0.0001"}},
            {{"timepoint", 3600000}, {"fundingRate", "0.0002"}},
            {{"timepoint", 7200000}, {"fundingRate", "invalid"}},
            {{"timepoint", 10800000}, {"fundingRate", "0.0003"}}
        });
        const auto funding = cfss::kucoin::parse_funding_rows(
            funding_rows, start, end, "2026-12-01T00:00:00Z");
        require(funding.size() == 1U, "funding parser must reject invalid and end-boundary rows");
        require(std::abs(funding[0]["funding_rate"].get<double>() - 0.0002) < 1e-12,
                "funding duplicate must be deterministically deduplicated");

        const json oi_rows = json::array({
            {{"ts", 3600000}, {"openInterest", "100"}},
            {{"ts", 3600000}, {"openInterest", "110"}},
            {{"ts", 7200000}, {"openInterest", "0"}},
            {{"ts", 10800000}, {"openInterest", "120"}}
        });
        const auto oi = cfss::kucoin::parse_open_interest_rows(
            oi_rows, contract, start, end, "2026-12-01T00:00:00Z");
        require(oi.size() == 1U, "OI parser must reject zero and end-boundary observations");
        require(oi[0]["open_interest"].get<double>() == 110.0,
                "OI duplicate must be deterministically deduplicated");
        require(oi[0]["open_interest_value_usd"].is_null(),
                "unavailable OI notional must never be fabricated");
        require(oi[0]["open_interest_value_currency"] == "UNAVAILABLE" &&
                oi[0]["value_usd_status"] == "UNAVAILABLE_REQUIRES_ALIGNED_MARK_PRICE",
                "hourly OI must not label unavailable notional as USD");

        const json daily_rows = json::array({
            {{"ts", 3600000}, {"openInterest", "200"}},
            {{"ts", 7200000}, {"openInterest", "210"}}
        });
        const auto daily_oi = cfss::kucoin::parse_open_interest_daily_rows(
            daily_rows, contract, start, end, "2026-12-01T00:00:00Z");
        require(daily_oi.size() == 2U, "daily OI parser must preserve valid daily observations");
        require(std::abs(daily_oi[0]["open_interest_base"].get<double>() - 0.2) < 1e-12,
                "daily OI contracts must normalize using contract multiplier");
        require(daily_oi[0]["open_interest_value_usd"].is_null() &&
                daily_oi[0]["open_interest_value_currency"] == "UNAVAILABLE" &&
                daily_oi[0]["value_usd_status"] == "UNAVAILABLE_REQUIRES_ALIGNED_MARK_PRICE",
                "daily OI notional must remain explicitly unavailable");

        const auto daily_url = cfss::kucoin::open_interest_daily_request_url(
            contract, start, end);
        const auto hourly_url = cfss::kucoin::open_interest_request_url(
            contract, start, end);
        require(daily_url.find("interval=1day") != std::string::npos,
                "daily OI URL must use the documented daily interval");
        require(hourly_url.find("interval=1hour") != std::string::npos,
                "hourly OI URL must use the documented hourly interval");
        require(cfss::kucoin::should_fetch_next_open_interest_page(100U, 7200000LL, start),
                "full OI page with older data must continue pagination");
        require(!cfss::kucoin::should_fetch_next_open_interest_page(99U, 7200000LL, start),
                "short OI page must stop pagination");

        std::cout << "KUCOIN_PROVIDER_TESTS=PASS cases=15\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "KUCOIN_PROVIDER_TESTS=FAIL reason=" << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
