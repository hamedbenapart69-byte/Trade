// Liquidity pools and sweeps v0.1 (causal).
// Definition: a POOL is >=2 confirmed swing highs (or lows) whose prices lie within tol = 0.25*ATR14 of their mean, the newest
// confirmed (confirm_idx <= t) and the oldest within `lookback` bars. Resting stops are hypothesised beyond the pool.
// SWEEP at bar t (bearish, pool of highs): h[t] > pool_level  AND  c[t] < pool_level  AND  the pool was not already swept
// after its newest member was confirmed. Mirror for lows (bullish). Signal is emitted at the close of t (execution next open).
// Invalidation/stop: the sweep bar's extreme (h[t] for bearish, l[t] for bullish).
// Hypothesis: sweep-and-reclaim of a multi-touch pool marks a failed breakout / stop run and mean-reverts.
// Falsification: pooled walk-forward OOS expectancy not > 0 with CI, or no improvement over the single-swing SWEEP_RECLAIM.
// Uses only data with index <= t. NOT_CALIBRATED, never actionable.
#pragma once
#include "cfss/analytical_core.hpp"
#include <cmath>
#include <optional>
#include <vector>

namespace cfss::analytical::liq {

inline constexpr const char* kVersion = "analytical_liquidity_v0.1";

struct Sweep {
    std::size_t idx{};          // bar index of the sweep (signal bar)
    bool bullish{};             // true = lows swept then reclaimed (long)
    double level{};             // pool level
    double stop{};              // sweep bar extreme
    std::size_t touches{};
};

struct Params { double tol_atr{0.25}; std::size_t lookback{120}; std::size_t min_touches{2}; std::size_t atr_period{14}; };

inline double atr_simple(const std::vector<Bar>& b, std::size_t i, std::size_t n) {
    if (i < n) return 0.0;
    double s = 0;
    for (std::size_t k = i + 1 - n; k <= i; ++k)
        s += std::max({b[k].h - b[k].l, std::abs(b[k].h - b[k - 1].c), std::abs(b[k].l - b[k - 1].c)});
    return s / static_cast<double>(n);
}

// swings: Core swings (each carries confirm_idx). Returns sweeps in chronological order.
inline std::vector<Sweep> detect(const std::vector<Bar>& b, const std::vector<Swing>& swings, const Params& p = {}) {
    std::vector<Sweep> out;
    std::vector<std::size_t> last_swept_hi, last_swept_lo;   // per-bar guard: newest member idx already swept
    std::size_t swept_hi_newest = static_cast<std::size_t>(-1), swept_lo_newest = static_cast<std::size_t>(-1);
    for (std::size_t t = p.atr_period + 1; t < b.size(); ++t) {
        const double atr = atr_simple(b, t - 1, p.atr_period);   // ATR known before bar t (no self-reference)
        if (atr <= 0) continue;
        const double tol = p.tol_atr * atr;
        for (int side = 0; side < 2; ++side) {
            const bool highs = side == 0;
            // collect candidate swings confirmed strictly before t, within lookback
            std::vector<const Swing*> cand;
            for (const auto& s : swings)
                if (s.high == highs && s.confirm_idx < t && t - s.idx <= p.lookback) cand.push_back(&s);
            if (cand.size() < p.min_touches) continue;
            // pool = newest swing plus all earlier ones within tol of it
            const Swing* newest = cand.back();
            std::size_t touches = 0;
            double mean = 0;
            for (const auto* s : cand)
                if (std::abs(s->price - newest->price) <= tol) { ++touches; mean += s->price; }
            if (touches < p.min_touches) continue;
            mean /= static_cast<double>(touches);
            const double level = highs ? std::max(newest->price, mean) : std::min(newest->price, mean);
            std::size_t& swept_newest = highs ? swept_hi_newest : swept_lo_newest;
            if (swept_newest == newest->idx) continue;
            // bars between newest swing's confirmation and t-1 must not already have traded through the level
            bool pre_swept = false;
            for (std::size_t k = newest->confirm_idx + 1; k < t && !pre_swept; ++k)
                pre_swept = highs ? b[k].h > level : b[k].l < level;
            if (pre_swept) { swept_newest = newest->idx; continue; }
            if (highs && b[t].h > level && b[t].c < level) {
                out.push_back({t, false, level, b[t].h, touches});
                swept_newest = newest->idx;
            } else if (!highs && b[t].l < level && b[t].c > level) {
                out.push_back({t, true, level, b[t].l, touches});
                swept_newest = newest->idx;
            } else if (highs ? b[t].h > level : b[t].l < level) {
                swept_newest = newest->idx;   // broke through and held: pool consumed, no reclaim signal
            }
        }
    }
    return out;
}

}  // namespace cfss::analytical::liq
