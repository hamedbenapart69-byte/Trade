#include "cfss/cars_residual.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace {
void require(bool value, const char* message) {
    if (!value) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

std::map<std::string, std::vector<cfss::cars::Bar>> fixture(std::size_t count,
                                                            bool shock = false) {
    using namespace cfss::cars;
    constexpr std::int64_t hour = 3'600'000LL;
    constexpr std::int64_t base_time = 1'700'000'000'000LL;
    std::map<std::string, std::vector<Bar>> result;
    std::array<double, 9> previous{};
    previous.fill(100.0);

    for (const char* symbol : universe) result[symbol] = {};
    for (std::size_t i = 0U; i < count; ++i) {
        const double btc_return = i == 0U
            ? 0.0
            : 0.0005 * std::sin(static_cast<double>(i) / 11.0) +
              0.0002 * std::cos(static_cast<double>(i) / 7.0);
        for (std::size_t asset = 0U; asset < universe.size(); ++asset) {
            double value_return = btc_return;
            if (asset > 0U) {
                const double beta = 0.8 + 0.12 * static_cast<double>(asset);
                value_return = beta * btc_return +
                    0.00015 * std::sin(static_cast<double>(i + asset * 3U) / 5.0);
            }
            if (shock && i == 221U && asset == 1U) value_return -= 0.035;
            if (shock && i == 221U && asset == 2U) value_return += 0.035;

            const double open = previous[asset];
            const double close = i == 0U ? open : open * std::exp(value_return);
            result[universe[asset]].push_back({
                base_time + static_cast<std::int64_t>(i) * hour, open, close, true
            });
            previous[asset] = close;
        }
    }
    return result;
}

const cfss::cars::Trade* find_trade(const cfss::cars::Result& result,
                                    std::int64_t signal_time_ms) {
    for (const auto& trade : result.trades)
        if (trade.signal_time_ms == signal_time_ms) return &trade;
    return nullptr;
}
}

int main() {
    using namespace cfss::cars;
    constexpr std::int64_t hour = 3'600'000LL;
    constexpr std::int64_t base_time = 1'700'000'000'000LL;

    // ۱) برآورد بتا فقط از ۱۶۸ بازده قبل از زمان تصمیم استفاده می‌کند.
    std::vector<std::array<double, 9>> returns(220U);
    for (std::size_t i = 1U; i < returns.size(); ++i) {
        const double btc = 0.001 * std::sin(static_cast<double>(i) / 8.0);
        returns[i][0] = btc;
        returns[i][1] = 0.0001 + 1.7 * btc;
    }
    const auto fit_before = estimate_beta(returns, 1U, 190U);
    require(fit_before.has_value() && std::abs(fit_before->beta - 1.7) < 1e-8,
            "OLS beta recovers a known synthetic BTC factor");
    returns[190U][1] = 0.75;
    const auto fit_after = estimate_beta(returns, 1U, 190U);
    require(fit_after.has_value() && std::abs(fit_after->beta - fit_before->beta) < 1e-12,
            "current decision return is excluded from the beta fit");

    // ۲) هم‌ترازی فقط timestampهای مشترک را نگه می‌دارد.
    auto gapped = fixture(240U);
    gapped["ETH"].erase(gapped["ETH"].begin() + 200);
    const auto aligned_gapped = align_series(gapped);
    require(aligned_gapped.size() == 239U, "alignment excludes an hour missing from one asset");

    // ۳) موتور روی دادهٔ مصنوعی اجرا می‌شود، اما خروجی فقط تحقیقاتی است.
    const auto data = fixture(260U, true);
    const Spec primary{4U, 1U, "CARS-4"};
    const auto result = run(data, primary);
    require(result.status == "PRELIMINARY_FUNDING_UNAVAILABLE" && !result.trades.empty(),
            "research probe emits preliminary trades without claiming final acceptance");
    require(result.aligned_bar_count == 260U, "all nine assets align over the complete fixture");

    const auto* shock_trade = find_trade(result, base_time + 221LL * hour);
    require(shock_trade != nullptr, "pre-registered non-overlapping scan observes the injected shock");
    require(shock_trade->long_legs.size() == 1U && shock_trade->short_legs.size() == 1U,
            "primary CARS specification uses exactly two legs");
    require(shock_trade->long_legs.front().symbol == "ETH" &&
            shock_trade->short_legs.front().symbol == "SOL",
            "negative residual is long and positive residual is short");

    // ۴) ورود بعد از بسته‌شدن سیگنال و خروج پس از چهار کندل کامل انجام می‌شود.
    require(shock_trade->entry_time_ms == shock_trade->signal_time_ms + hour,
            "entry is at the next hourly open");
    require(shock_trade->exit_time_ms == shock_trade->entry_time_ms + 4LL * hour,
            "exit is at the open after four complete holding bars");

    // ۵) وزن‌ها بتا-خنثی‌اند و وزن ناخالص دو سمت برابر یک است.
    double long_beta_exposure = 0.0, short_beta_exposure = 0.0;
    double gross_weight = 0.0;
    for (const auto& leg : shock_trade->long_legs) {
        long_beta_exposure += leg.notional_weight * leg.beta;
        gross_weight += leg.notional_weight;
    }
    for (const auto& leg : shock_trade->short_legs) {
        short_beta_exposure += leg.notional_weight * leg.beta;
        gross_weight += leg.notional_weight;
    }
    require(std::abs(long_beta_exposure - short_beta_exposure) < 1e-10,
            "long and short basket first-order BTC beta exposures cancel");
    require(std::abs(gross_weight - 1.0) < 1e-10,
            "gross notional weights sum to one");

    // ۶) تفسیر محافظه‌کارانه هزینه دقیقاً دو برابر تفسیر round-trip است.
    require(std::abs((shock_trade->net_cost_a - shock_trade->net_cost_b) - 0.0006) < 1e-12,
            "per-side cost interpretation doubles round-trip cost");
    require(std::abs((shock_trade->gross_return - shock_trade->net_cost_a) - 0.0006) < 1e-12,
            "cost A is deducted from gross portfolio return");

    // ۷) دادهٔ ناکافی و grid خارج از ثبت اولیه هرگز به معامله تبدیل نمی‌شود.
    const auto short_history = run(fixture(120U), primary);
    require(short_history.status == "UNAVAILABLE" && short_history.trades.empty(),
            "insufficient history fails closed");
    const auto invalid_spec = run(data, Spec{2U, 1U, "CARS-BAD"});
    require(invalid_spec.status == "UNAVAILABLE" && invalid_spec.trades.empty(),
            "unregistered hold horizons are rejected");

    // ۸) BTC فقط عامل بازار است و هرگز به‌عنوان یکی از دو لگ انتخاب نمی‌شود.
    for (const auto& trade : result.trades) {
        for (const auto& leg : trade.long_legs) require(leg.symbol != "BTC", "BTC is not a long basket asset");
        for (const auto& leg : trade.short_legs) require(leg.symbol != "BTC", "BTC is not a short basket asset");
    }

    std::cout << "CARS_V1_TESTS=PASS\n";
    std::cout << "CARS_SYNTHETIC_TRADES=" << result.metrics.trade_count << '\n';
    return 0;
}
