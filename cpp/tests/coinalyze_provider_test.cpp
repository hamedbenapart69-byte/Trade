#include "cfss/coinalyze_provider.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace cfss::coinalyze;

namespace {
int failures = 0;
void check(bool condition, const char* name) {
    if (!condition) { ++failures; std::cerr << "FAIL: " << name << '\n'; }
}

HttpResponse response(long status, std::string body, std::string retry_after = {}) {
    return {status, CURLE_OK, std::move(body), std::move(retry_after)};
}
} // namespace

int main() {
    check(join_symbols({"BTCUSDT_PERP.A", "ETHUSDT_PERP.A"}) ==
          "BTCUSDT_PERP.A,ETHUSDT_PERP.A", "symbols joined deterministically");
    bool too_many = false;
    try {
        std::vector<std::string> symbols(21U, "BTCUSDT_PERP.A");
        (void)join_symbols(symbols);
    } catch (const std::invalid_argument&) { too_many = true; }
    check(too_many, "more than 20 symbols rejected");
    bool unsafe = false;
    try { (void)join_symbols({"BTCUSDT_PERP.A&api_key=leak"}); }
    catch (const std::invalid_argument&) { unsafe = true; }
    check(unsafe, "query injection in symbol rejected");
    check(data_unit_from_market("BASE_ASSET") == DataUnit::BASE_ASSET &&
          data_unit_from_market("QUOTE_ASSET") == DataUnit::QUOTE_ASSET &&
          data_unit_from_market("CONTRACTS") == DataUnit::CONTRACTS,
          "market volume denomination parsed without unit guessing");
    check(valid_interval("4hour") && valid_interval("daily") && !valid_interval("7hour"),
          "only documented intervals accepted");

    int calls = 0;
    std::string seen_url;
    std::string seen_key;
    const Transport fake = [&](const std::string& url, const std::string& key) {
        ++calls; seen_url = url; seen_key = key;
        if (url.find("/future-markets") != std::string::npos) {
            return response(200, R"([
              {"symbol":"BTCUSDT_PERP.A","exchange":"A","symbol_on_exchange":"BTCUSDT","base_asset":"BTC","quote_asset":"USDT","is_perpetual":true,"margined":"STABLE","oi_lq_vol_denominated_in":"QUOTE_ASSET","has_long_short_ratio_data":true,"has_ohlcv_data":true,"has_buy_sell_data":true},
              {"symbol":"BTCUSDT_PERP.B","exchange":"B","symbol_on_exchange":"BTCUSDT","base_asset":"BTC","quote_asset":"USDT","is_perpetual":false,"margined":"STABLE","oi_lq_vol_denominated_in":"BASE_ASSET","has_long_short_ratio_data":false,"has_ohlcv_data":true,"has_buy_sell_data":false},
              {"symbol":"ETHUSDT_PERP.A","exchange":"A","symbol_on_exchange":"ETHUSDT","base_asset":"ETH","quote_asset":"USDT","is_perpetual":true,"margined":"COIN","oi_lq_vol_denominated_in":"BASE_ASSET","has_long_short_ratio_data":true,"has_ohlcv_data":true,"has_buy_sell_data":false}
            ])");
        }
        if (url.find("/open-interest") != std::string::npos) {
            return response(200, R"([{"symbol":"BTCUSDT_PERP.A","value":123456.5,"update":1760000000000}])");
        }
        return response(404, R"({"message":"not found"})");
    };
    Client client{"unit-test-key", fake, 38U};
    const auto raw_markets = client.future_markets();
    check(calls == 1, "future markets makes one request");
    check(seen_url.find("unit-test-key") == std::string::npos && seen_key == "unit-test-key",
          "API key is not placed in URL");
    const auto markets = parse_future_markets(raw_markets);
    check(markets.size() == 3U, "market metadata parsed");
    const auto eligible = filter_linear_usdt_perpetuals(markets, {"BTC", "ETH"});
    check(eligible.size() == 1U && eligible.front().base_asset == "BTC",
          "only stable-margined USDT perpetual with OHLCV is eligible");

    const auto oi = parse_current_metrics(client.open_interest({"BTCUSDT_PERP.A"}), DataUnit::USD);
    check(oi.size() == 1U && oi.front().symbol == "BTCUSDT_PERP.A" &&
          oi.front().value == 123456.5 && oi.front().unit == DataUnit::USD &&
          oi.front().update_ms == 1760000000000LL, "current open interest parsed with unit and symbol");

    bool missing_key = false;
    int missing_key_calls = 0;
    try {
        Client no_key{"", [&](const std::string&, const std::string&) {
            ++missing_key_calls; return response(200, "[]");
        }};
        (void)no_key.exchanges();
    } catch (const std::runtime_error& e) {
        missing_key = std::string{e.what()} == "coinalyze_api_key_missing";
    }
    check(missing_key && missing_key_calls == 0, "missing key fails before network request");

    bool rate_cost_rejected = false;
    int rate_calls = 0;
    try {
        Client low_budget{"key", [&](const std::string&, const std::string&) {
            ++rate_calls; return response(200, "[]");
        }, 1U};
        (void)low_budget.open_interest({"BTCUSDT_PERP.A", "ETHUSDT_PERP.A"});
    } catch (const std::invalid_argument&) { rate_cost_rejected = true; }
    check(rate_cost_rejected && rate_calls == 0, "symbol cost cannot exceed configured rate budget");

    const auto ohlcv = parse_ohlcv_history(json::parse(R"([
      {"symbol":"BTCUSDT_PERP.A","history":[
        {"t":1760000000,"o":100,"h":110,"l":95,"c":105,"v":1000,"bv":600,"tx":100,"btx":65}
      ]}
    ])"), DataUnit::QUOTE_ASSET);
    check(ohlcv.size() == 1U && ohlcv.front().symbol == "BTCUSDT_PERP.A" &&
          ohlcv.front().volume_unit == DataUnit::QUOTE_ASSET &&
          ohlcv.front().time_ms == 1760000000000LL,
          "OHLCV timestamp seconds normalized to milliseconds");
    check(ohlcv.front().sell_volume && *ohlcv.front().sell_volume == 400.0 &&
          ohlcv.front().sell_trades && *ohlcv.front().sell_trades == 35.0,
          "buy/sell volume and trade counts derived from documented fields");

    const auto funding_history = parse_candlestick_history(json::parse(R"([
      {"symbol":"BTCUSDT_PERP.A","history":[{"t":1760000000,"o":0.01,"h":0.02,"l":0.005,"c":0.015}]}
    ])"), DataUnit::PERCENT);
    check(funding_history.size() == 1U && funding_history.front().symbol == "BTCUSDT_PERP.A" &&
          funding_history.front().unit == DataUnit::PERCENT &&
          funding_history.front().close == 0.015, "funding history preserves symbol and percent unit");

    const auto liqs = parse_liquidation_history(json::parse(R"([
      {"symbol":"BTCUSDT_PERP.A","history":[{"t":1760000000,"l":1200,"s":800}]}
    ])"), DataUnit::USD);
    check(liqs.size() == 1U && liqs.front().symbol == "BTCUSDT_PERP.A" &&
          liqs.front().volume_unit == DataUnit::USD &&
          liqs.front().long_liquidation_volume == 1200.0 &&
          liqs.front().short_liquidation_volume == 800.0, "long and short liquidation volumes parsed");

    const auto ls = parse_long_short_ratio_history(json::parse(R"([
      {"symbol":"BTCUSDT_PERP.A","history":[{"t":1760000000,"r":1.5,"l":60,"s":40}]}
    ])"));
    check(ls.size() == 1U && ls.front().symbol == "BTCUSDT_PERP.A" && ls.front().ratio == 1.5 &&
          ls.front().long_percent == 60.0 && ls.front().short_percent == 40.0,
          "long short ratio and shares parsed");

    bool bad_ohlcv = false;
    try {
        (void)parse_ohlcv_history(json::parse(R"([
          {"symbol":"BTCUSDT_PERP.A","history":[
            {"t":1760000000,"o":100,"h":110,"l":95,"c":105,"v":100,"bv":101}
          ]}
        ])"), DataUnit::QUOTE_ASSET);
    } catch (const std::runtime_error&) { bad_ohlcv = true; }
    check(bad_ohlcv, "buy volume greater than total volume rejected");

    std::cout << "Coinalyze provider checks: " << (failures == 0 ? "PASS" : "FAIL")
              << " failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
