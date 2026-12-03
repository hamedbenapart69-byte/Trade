#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>
#include <utility>

#include <nlohmann/json.hpp>

namespace cfss::cars {

using json = nlohmann::json;

inline constexpr std::array<const char*, 9> universe{
    "BTC", "ETH", "SOL", "BNB", "XRP", "DOGE", "ADA", "LINK", "AVAX"
};
inline constexpr std::size_t kBetaLookback = 168U;

struct Bar {
    std::int64_t timestamp_ms{};
    double open{};
    double close{};
    bool closed{false};
};

struct AlignedBar {
    std::int64_t timestamp_ms{};
    std::array<double, 9> open{};
    std::array<double, 9> close{};
};

struct BetaFit {
    double alpha{};
    double beta{};
};

struct Leg {
    std::string symbol;
    double beta{};
    double notional_weight{};
    double entry_price{};
    double exit_price{};
    double simple_return{};
};

struct Trade {
    std::int64_t signal_time_ms{};
    std::int64_t entry_time_ms{};
    std::int64_t exit_time_ms{};
    std::vector<Leg> long_legs;
    std::vector<Leg> short_legs;
    double long_beta{};
    double short_beta{};
    double gross_return{};
    double net_cost_a{};
    double net_cost_b{};
};

struct Metrics {
    std::size_t trade_count{};
    std::size_t wins_cost_a{};
    std::size_t wins_cost_b{};
    std::optional<double> win_rate_cost_a;
    std::optional<double> win_rate_cost_b;
    std::optional<double> profit_factor_cost_a;
    std::optional<double> profit_factor_cost_b;
    std::optional<double> mean_net_cost_a;
    std::optional<double> mean_net_cost_b;
    std::optional<double> trade_sharpe_cost_b;
    std::optional<double> max_drawdown_cost_b;
};

struct Spec {
    std::size_t hold_hours{4U};
    std::size_t assets_per_side{1U};
    std::string id;
};

struct Result {
    Spec spec;
    std::string status{"UNAVAILABLE"};
    std::string reason;
    std::size_t aligned_bar_count{};
    std::size_t skipped_decisions{};
    Metrics metrics;
    std::vector<Trade> trades;
};

inline bool finite_positive(double value) {
    return std::isfinite(value) && value > 0.0;
}

inline std::optional<double> finite_number(const json& row, const char* key) {
    if (!row.is_object() || !row.contains(key) || !row.at(key).is_number()) return std::nullopt;
    const double value = row.at(key).get<double>();
    return std::isfinite(value) ? std::optional<double>{value} : std::nullopt;
}

inline std::map<std::string, std::vector<Bar>> load_series(const json& l1) {
    if (!l1.is_object() || !l1.contains("instruments") || !l1.at("instruments").is_array())
        throw std::invalid_argument("CARS_L1_INSTRUMENTS_MISSING");

    std::map<std::string, std::vector<Bar>> series;
    for (const auto& instrument : l1.at("instruments")) {
        const auto base = instrument.value("base", std::string{});
        if (base.empty() || !instrument.contains("candles") || !instrument.at("candles").is_array())
            throw std::invalid_argument("CARS_INSTRUMENT_SCHEMA_INVALID");
        if (series.contains(base)) throw std::invalid_argument("CARS_DUPLICATE_CANONICAL_ASSET:" + base);

        auto& rows = series[base];
        for (const auto& candle : instrument.at("candles")) {
            if (!candle.is_object() || !candle.contains("timestamp_ms") ||
                !candle.at("timestamp_ms").is_number_integer()) continue;
            if (!candle.value("closed", false)) continue;
            const auto timestamp = candle.at("timestamp_ms").get<std::int64_t>();
            const auto open = finite_number(candle, "open");
            const auto close = finite_number(candle, "close");
            if (timestamp <= 0 || !open || !close || !finite_positive(*open) || !finite_positive(*close))
                continue;
            rows.push_back({timestamp, *open, *close, true});
        }
        std::sort(rows.begin(), rows.end(), [](const Bar& a, const Bar& b) {
            return a.timestamp_ms < b.timestamp_ms;
        });
        for (std::size_t i = 1U; i < rows.size(); ++i) {
            if (rows[i - 1U].timestamp_ms == rows[i].timestamp_ms)
                throw std::invalid_argument("CARS_DUPLICATE_CANDLE_TIMESTAMP:" + base);
        }
    }

    for (const char* symbol : universe) {
        if (!series.contains(symbol) || series.at(symbol).empty())
            throw std::invalid_argument(std::string{"CARS_REQUIRED_ASSET_MISSING:"} + symbol);
    }
    return series;
}

inline std::vector<AlignedBar> align_series(
    const std::map<std::string, std::vector<Bar>>& series) {
    using Index = std::map<std::int64_t, Bar>;
    std::array<Index, universe.size()> indexed;
    for (std::size_t asset = 0U; asset < universe.size(); ++asset) {
        const auto found = series.find(universe[asset]);
        if (found == series.end()) return {};
        for (const auto& bar : found->second) {
            if (!bar.closed || bar.timestamp_ms <= 0 || !finite_positive(bar.open) ||
                !finite_positive(bar.close)) continue;
            if (!indexed[asset].emplace(bar.timestamp_ms, bar).second)
                throw std::invalid_argument("CARS_DUPLICATE_ALIGNED_TIMESTAMP");
        }
    }

    std::vector<AlignedBar> aligned;
    for (const auto& [timestamp, btc_bar] : indexed[0]) {
        (void)btc_bar;
        AlignedBar row{};
        row.timestamp_ms = timestamp;
        bool complete = true;
        for (std::size_t asset = 0U; asset < universe.size(); ++asset) {
            const auto found = indexed[asset].find(timestamp);
            if (found == indexed[asset].end()) {
                complete = false;
                break;
            }
            row.open[asset] = found->second.open;
            row.close[asset] = found->second.close;
        }
        if (complete) aligned.push_back(row);
    }
    return aligned;
}

inline std::optional<BetaFit> estimate_beta(
    const std::vector<std::array<double, 9>>& returns,
    std::size_t asset_index,
    std::size_t decision_index,
    std::size_t lookback = kBetaLookback) {
    if (asset_index == 0U || asset_index >= universe.size() ||
        lookback < 2U || decision_index < lookback + 1U) return std::nullopt;

    double mean_x = 0.0;
    double mean_y = 0.0;
    for (std::size_t i = decision_index - lookback; i < decision_index; ++i) {
        const double x = returns[i][0];
        const double y = returns[i][asset_index];
        if (!std::isfinite(x) || !std::isfinite(y)) return std::nullopt;
        mean_x += x;
        mean_y += y;
    }
    mean_x /= static_cast<double>(lookback);
    mean_y /= static_cast<double>(lookback);

    double covariance = 0.0;
    double variance_x = 0.0;
    for (std::size_t i = decision_index - lookback; i < decision_index; ++i) {
        const double dx = returns[i][0] - mean_x;
        const double dy = returns[i][asset_index] - mean_y;
        covariance += dx * dy;
        variance_x += dx * dx;
    }
    if (!std::isfinite(variance_x) || variance_x <= 1e-14) return std::nullopt;
    const double beta = covariance / variance_x;
    const double alpha = mean_y - beta * mean_x;
    if (!std::isfinite(beta) || !std::isfinite(alpha) || beta <= 0.0) return std::nullopt;
    return BetaFit{alpha, beta};
}

inline Metrics calculate_metrics(const std::vector<Trade>& trades) {
    Metrics m{};
    m.trade_count = trades.size();
    if (trades.empty()) return m;

    double wins_a = 0.0, wins_b = 0.0;
    double gross_profit_a = 0.0, gross_loss_a = 0.0;
    double gross_profit_b = 0.0, gross_loss_b = 0.0;
    double sum_a = 0.0, sum_b = 0.0, sum_sq_b = 0.0;
    double equity = 1.0, peak = 1.0, max_dd = 0.0;

    for (const auto& trade : trades) {
        const double a = trade.net_cost_a;
        const double b = trade.net_cost_b;
        sum_a += a;
        sum_b += b;
        sum_sq_b += b * b;
        if (a > 0.0) { wins_a += 1.0; gross_profit_a += a; }
        else if (a < 0.0) gross_loss_a += -a;
        if (b > 0.0) { wins_b += 1.0; gross_profit_b += b; }
        else if (b < 0.0) gross_loss_b += -b;

        equity *= (1.0 + b);
        peak = std::max(peak, equity);
        if (peak > 0.0) max_dd = std::max(max_dd, (peak - equity) / peak);
    }

    const double n = static_cast<double>(trades.size());
    m.wins_cost_a = static_cast<std::size_t>(wins_a);
    m.wins_cost_b = static_cast<std::size_t>(wins_b);
    m.win_rate_cost_a = wins_a / n;
    m.win_rate_cost_b = wins_b / n;
    if (gross_loss_a > 0.0) m.profit_factor_cost_a = gross_profit_a / gross_loss_a;
    if (gross_loss_b > 0.0) m.profit_factor_cost_b = gross_profit_b / gross_loss_b;
    m.mean_net_cost_a = sum_a / n;
    m.mean_net_cost_b = sum_b / n;
    const double mean_b = sum_b / n;
    const double variance_b = std::max(0.0, sum_sq_b / n - mean_b * mean_b);
    if (variance_b > 1e-18) m.trade_sharpe_cost_b = mean_b / std::sqrt(variance_b);
    m.max_drawdown_cost_b = max_dd;
    return m;
}

inline Result run(const std::map<std::string, std::vector<Bar>>& series, const Spec& spec) {
    Result result{};
    result.spec = spec;
    if ((spec.hold_hours != 1U && spec.hold_hours != 4U) ||
        spec.assets_per_side < 1U || spec.assets_per_side > 3U) {
        result.reason = "CARS_SPEC_OUTSIDE_PREREGISTERED_GRID";
        return result;
    }

    const auto aligned = align_series(series);
    result.aligned_bar_count = aligned.size();
    if (aligned.size() < kBetaLookback + spec.hold_hours + 3U) {
        result.reason = "CARS_INSUFFICIENT_SYNCHRONIZED_HISTORY";
        return result;
    }

    std::vector<std::array<double, 9>> returns(aligned.size());
    for (std::size_t i = 1U; i < aligned.size(); ++i) {
        for (std::size_t asset = 0U; asset < universe.size(); ++asset) {
            if (aligned[i].timestamp_ms - aligned[i - 1U].timestamp_ms != 3'600'000LL) {
                returns[i][asset] = std::numeric_limits<double>::quiet_NaN();
            } else {
                returns[i][asset] = std::log(aligned[i].close[asset] / aligned[i - 1U].close[asset]);
            }
            if (!std::isfinite(returns[i][asset])) {
                result.reason = "CARS_NONFINITE_RETURN";
                return result;
            }
        }
    }

    std::size_t next_allowed_signal_index = kBetaLookback + 1U;
    for (std::size_t t = kBetaLookback + 1U;
         t + 1U + spec.hold_hours < aligned.size(); ++t) {
        if (t < next_allowed_signal_index) continue;

        struct RankedAsset { std::size_t index; double residual; double beta; };
        std::vector<RankedAsset> ranked;
        ranked.reserve(8U);
        bool valid = true;
        for (std::size_t asset = 1U; asset < universe.size(); ++asset) {
            const auto fit = estimate_beta(returns, asset, t);
            if (!fit) { valid = false; break; }
            const double residual = returns[t][asset] - fit->alpha - fit->beta * returns[t][0];
            if (!std::isfinite(residual)) { valid = false; break; }
            ranked.push_back({asset, residual, fit->beta});
        }
        if (!valid || ranked.size() != 8U) {
            ++result.skipped_decisions;
            continue;
        }

        std::sort(ranked.begin(), ranked.end(), [](const RankedAsset& a, const RankedAsset& b) {
            if (a.residual != b.residual) return a.residual < b.residual;
            return std::string(universe[a.index]) < std::string(universe[b.index]);
        });

        const std::size_t k = spec.assets_per_side;
        double long_beta = 0.0, short_beta = 0.0;
        for (std::size_t i = 0U; i < k; ++i) {
            long_beta += ranked[i].beta;
            short_beta += ranked[ranked.size() - 1U - i].beta;
        }
        long_beta /= static_cast<double>(k);
        short_beta /= static_cast<double>(k);
        if (!finite_positive(long_beta) || !finite_positive(short_beta)) {
            ++result.skipped_decisions;
            continue;
        }

        const double beta_sum = long_beta + short_beta;
        const double long_total_weight = short_beta / beta_sum;
        const double short_total_weight = long_beta / beta_sum;
        const std::size_t entry_index = t + 1U;
        const std::size_t exit_index = entry_index + spec.hold_hours;
        const auto expected_entry = aligned[t].timestamp_ms + 3'600'000LL;
        const auto expected_exit = expected_entry +
            static_cast<std::int64_t>(spec.hold_hours) * 3'600'000LL;
        if (aligned[entry_index].timestamp_ms != expected_entry ||
            aligned[exit_index].timestamp_ms != expected_exit) {
            ++result.skipped_decisions;
            continue;
        }
        Trade trade{};
        trade.signal_time_ms = aligned[t].timestamp_ms;
        trade.entry_time_ms = aligned[entry_index].timestamp_ms;
        trade.exit_time_ms = aligned[exit_index].timestamp_ms;
        trade.long_beta = long_beta;
        trade.short_beta = short_beta;

        const double per_leg_weight_long = long_total_weight / static_cast<double>(k);
        const double per_leg_weight_short = short_total_weight / static_cast<double>(k);
        for (std::size_t i = 0U; i < k; ++i) {
            const auto& item = ranked[i];
            const double entry = aligned[entry_index].open[item.index];
            const double exit = aligned[exit_index].open[item.index];
            if (!finite_positive(entry) || !finite_positive(exit)) { valid = false; break; }
            const double simple_return = (exit / entry) - 1.0;
            trade.long_legs.push_back({universe[item.index], item.beta, per_leg_weight_long,
                                       entry, exit, simple_return});
            trade.gross_return += per_leg_weight_long * simple_return;
        }
        for (std::size_t i = 0U; valid && i < k; ++i) {
            const auto& item = ranked[ranked.size() - 1U - i];
            const double entry = aligned[entry_index].open[item.index];
            const double exit = aligned[exit_index].open[item.index];
            if (!finite_positive(entry) || !finite_positive(exit)) { valid = false; break; }
            const double simple_return = (exit / entry) - 1.0;
            trade.short_legs.push_back({universe[item.index], item.beta, per_leg_weight_short,
                                        entry, exit, simple_return});
            trade.gross_return -= per_leg_weight_short * simple_return;
        }
        if (!valid || !std::isfinite(trade.gross_return)) {
            ++result.skipped_decisions;
            continue;
        }

        // تفسیر A: نرخ‌های هزینه کل رفت‌وبرگشت هستند؛ تفسیر B: نرخ‌ها برای هر سمت هستند.
        constexpr double cost_a = 0.0006;
        constexpr double cost_b = 0.0012;
        trade.net_cost_a = trade.gross_return - cost_a;
        trade.net_cost_b = trade.gross_return - cost_b;
        result.trades.push_back(std::move(trade));
        next_allowed_signal_index = t + spec.hold_hours;
    }

    result.metrics = calculate_metrics(result.trades);
    result.status = result.trades.empty() ? "NO_TRADES" : "PRELIMINARY_FUNDING_UNAVAILABLE";
    result.reason = result.trades.empty()
        ? "NO_VALID_SYNCHRONIZED_RESIDUAL_PAIR"
        : "COSTED_EX_FUNDING_RESEARCH_SCREEN_ONLY; FUNDING_WALK_FORWARD_DSR_PBO_NOT_INCLUDED";
    return result;
}

inline json to_json(const Result& result) {
    json trades = json::array();
    for (const auto& trade : result.trades) {
        json longs = json::array(), shorts = json::array();
        for (const auto& leg : trade.long_legs) {
            longs.push_back({{"symbol", leg.symbol}, {"beta", leg.beta},
                {"notional_weight", leg.notional_weight}, {"entry_price", leg.entry_price},
                {"exit_price", leg.exit_price}, {"simple_return", leg.simple_return}});
        }
        for (const auto& leg : trade.short_legs) {
            shorts.push_back({{"symbol", leg.symbol}, {"beta", leg.beta},
                {"notional_weight", leg.notional_weight}, {"entry_price", leg.entry_price},
                {"exit_price", leg.exit_price}, {"log_return", leg.log_return}});
        }
        trades.push_back({{"signal_time_ms", trade.signal_time_ms},
            {"entry_time_ms", trade.entry_time_ms}, {"exit_time_ms", trade.exit_time_ms},
            {"long_beta", trade.long_beta}, {"short_beta", trade.short_beta},
            {"long_legs", longs}, {"short_legs", shorts},
            {"gross_return", trade.gross_return},
            {"net_cost_a", trade.net_cost_a}, {"net_cost_b", trade.net_cost_b},
            {"funding_status", "UNAVAILABLE_NOT_INCLUDED"}});
    }
    const auto& m = result.metrics;
    return {
        {"spec_id", result.spec.id}, {"hold_hours", result.spec.hold_hours},
        {"assets_per_side", result.spec.assets_per_side}, {"status", result.status},
        {"reason", result.reason}, {"aligned_bar_count", result.aligned_bar_count},
        {"skipped_decisions", result.skipped_decisions}, {"trade_count", m.trade_count},
        {"win_rate_cost_a", m.win_rate_cost_a ? json(*m.win_rate_cost_a) : json(nullptr)},
        {"win_rate_cost_b", m.win_rate_cost_b ? json(*m.win_rate_cost_b) : json(nullptr)},
        {"profit_factor_cost_a", m.profit_factor_cost_a ? json(*m.profit_factor_cost_a) : json(nullptr)},
        {"profit_factor_cost_b", m.profit_factor_cost_b ? json(*m.profit_factor_cost_b) : json(nullptr)},
        {"mean_net_cost_a", m.mean_net_cost_a ? json(*m.mean_net_cost_a) : json(nullptr)},
        {"mean_net_cost_b", m.mean_net_cost_b ? json(*m.mean_net_cost_b) : json(nullptr)},
        {"trade_sharpe_cost_b", m.trade_sharpe_cost_b ? json(*m.trade_sharpe_cost_b) : json(nullptr)},
        {"max_drawdown_cost_b", m.max_drawdown_cost_b ? json(*m.max_drawdown_cost_b) : json(nullptr)},
        {"funding_status", "UNAVAILABLE_NOT_INCLUDED"},
        {"walk_forward_status", "NOT_IMPLEMENTED"},
        {"dsr_status", "NOT_IMPLEMENTED"},
        {"pbo_status", "NOT_IMPLEMENTED"},
        {"actionable", false}, {"signals_enabled", false},
        {"order_execution_enabled", false}, {"trades", trades}
    };
}

} // namespace cfss::cars
