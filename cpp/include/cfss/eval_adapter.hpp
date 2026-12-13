#pragma once
// Adapter: analytical Core / observation output -> evaluation signals (research only).
// Read-only consumer of the Core. Not wired into C10, the risk gate or any production app.
// Pre-registered mapping (docs/plans/2026-12-08-analytical-validation-slrp-v1.md):
//   stop   = the structural invalidation level of the observation (never optimised)
//   target = entry reference close +/- rr * |close - stop|   (rr is a grid parameter, not tuned on OOS)
//   a signal whose stop distance is below kMinStopAtr * ATR14 is discarded (noise-level stop)
// Every signal is emitted at the bar whose CLOSE confirmed the event, so execution is at the next open.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#include "cfss/analytical_core.hpp"
#include "cfss/analytical_observations.hpp"
#include "cfss/analytical_liquidity.hpp"
#include "cfss/eval_framework.hpp"

namespace cfss::eval_adapter {

constexpr double kMinStopAtr = 0.5;

struct RawSignal {
    std::size_t idx{0};        // bar index whose close confirmed the event
    eval::Dir dir{eval::Dir::LONG};
    double stop{0};
    std::string module;        // e.g. CORE_BOS, CORE_CHOCH, CORE_CANDLE, FAILED_BREAKOUT, DOUBLE_TOP ...
    std::string family;        // CORE_STRUCTURE | CORE_CANDLE | PRICE_ACTION | CHART_PATTERN
};

inline std::vector<eval::Candle> to_candles(const std::vector<analytical::Bar>& b) {
    std::vector<eval::Candle> c;
    c.reserve(b.size());
    for (const auto& x : b) c.push_back({x.open_ms, x.o, x.h, x.l, x.c});
    return c;
}

inline double atr14_at(const std::vector<analytical::Bar>& b, std::size_t t) {
    if (t < 14) return 0.0;
    double s = 0;
    for (std::size_t i = t - 13; i <= t; ++i)
        s += std::max({b[i].h - b[i].l, std::fabs(b[i].h - b[i - 1].c), std::fabs(b[i].l - b[i - 1].c)});
    return s / 14.0;
}

inline bool stop_ok(const std::vector<analytical::Bar>& b, std::size_t idx, eval::Dir d, double stop) {
    if (!(stop > 0) || idx >= b.size()) return false;
    const double px = b[idx].c;
    const double sgn = d == eval::Dir::LONG ? 1.0 : -1.0;
    if (sgn * (px - stop) <= 0) return false;  // stop must be on the losing side
    const double atr = atr14_at(b, idx);
    if (!(atr > 0)) return false;
    return std::fabs(px - stop) >= kMinStopAtr * atr;
}

// Core structure events (BOS / CHoCH). Stop = last CONFIRMED opposite swing known at the event bar.
inline std::vector<RawSignal> core_structure_signals(const std::vector<analytical::Bar>& b, const analytical::Analysis& a) {
    std::vector<RawSignal> out;
    for (const auto& e : a.events) {
        const bool lng = e.bullish;
        double stop = 0;
        for (const auto& s : a.swings) {
            if (s.confirm_idx > e.idx) break;  // only swings usable at the event bar
            if (s.high != lng) stop = s.price;  // long: last swing low; short: last swing high
        }
        const eval::Dir d = lng ? eval::Dir::LONG : eval::Dir::SHORT;
        if (!stop_ok(b, e.idx, d, stop)) continue;
        out.push_back({e.idx, d, stop, e.type == "CHOCH" ? "CORE_CHOCH" : "CORE_BOS", "CORE_STRUCTURE"});
    }
    return out;
}

// Liquidity-pool sweep-and-reclaim signals (multi-touch pools). Stop = sweep-bar extreme.
inline void liquidity_signals(const std::vector<analytical::Bar>& b, const analytical::Analysis& a, std::vector<RawSignal>& out) {
    for (const auto& s : analytical::liq::detect(b, a.swings)) {
        const eval::Dir d = s.bullish ? eval::Dir::LONG : eval::Dir::SHORT;
        if (!stop_ok(b, s.idx, d, s.stop)) continue;
        out.push_back({s.idx, d, s.stop, s.bullish ? "LIQ_SWEEP_LOW" : "LIQ_SWEEP_HIGH", "LIQUIDITY_POOL"});
    }
}

// Observation signals (price action + chart patterns): CONFIRMED only; stop = invalidation_level.
// Call with a result computed at as_of >= confirmed_idx; idx is expressed in the SAME bar array as `b`.
inline void observation_signals(const std::vector<analytical::Bar>& b, const analytical::v02::Result& r,
                                std::vector<RawSignal>& out) {
    auto add = [&](const analytical::v02::Observation& o, const char* family) {
        if (o.status != "CONFIRMED" || !o.confirmed_idx || o.direction == "NONE") return;
        const eval::Dir d = o.direction == "BULLISH" ? eval::Dir::LONG : eval::Dir::SHORT;
        const std::size_t idx = *o.confirmed_idx;
        if (!stop_ok(b, idx, d, o.invalidation_level)) return;
        out.push_back({idx, d, o.invalidation_level, o.type, family});
    };
    for (const auto& o : r.price_action) add(o, "PRICE_ACTION");
    for (const auto& o : r.chart_patterns) add(o, "CHART_PATTERN");
}

// Contextual candle patterns on the last bar of a window (Core evaluates only its latest bar).
inline void candle_signals(const std::vector<analytical::Bar>& window, std::size_t abs_idx_of_last,
                           const analytical::Analysis& a, std::vector<RawSignal>& out) {
    if (a.data_status != "OK" || window.empty()) return;
    const analytical::Bar& c = window.back();
    for (const auto& p : a.candles) {
        if (p.bias == 0 || !p.contextual) continue;
        const eval::Dir d = p.bias > 0 ? eval::Dir::LONG : eval::Dir::SHORT;
        const double stop = p.bias > 0 ? c.l : c.h;
        if (!stop_ok(window, window.size() - 1, d, stop)) continue;
        out.push_back({abs_idx_of_last, d, stop, "CORE_CANDLE", "CORE_CANDLE"});
    }
}

// Same raw signal on the same bar+direction+module is one signal (no double counting).
inline void dedupe(std::vector<RawSignal>& s) {
    std::stable_sort(s.begin(), s.end(), [](const RawSignal& a, const RawSignal& b) {
        if (a.idx != b.idx) return a.idx < b.idx;
        if (a.module != b.module) return a.module < b.module;
        return static_cast<int>(a.dir) < static_cast<int>(b.dir);
    });
    s.erase(std::unique(s.begin(), s.end(), [](const RawSignal& a, const RawSignal& b) {
                return a.idx == b.idx && a.module == b.module && a.dir == b.dir;
            }), s.end());
}

inline std::vector<eval::SignalEvent> to_events(const std::vector<RawSignal>& raw, const std::vector<analytical::Bar>& b,
                                                double rr, std::size_t max_hold) {
    std::vector<eval::SignalEvent> ev;
    for (const auto& r : raw) {
        if (r.idx >= b.size()) continue;
        const double px = b[r.idx].c;
        const double sgn = r.dir == eval::Dir::LONG ? 1.0 : -1.0;
        eval::SignalEvent e;
        e.signal_idx = r.idx;
        e.dir = r.dir;
        e.stop_price = r.stop;
        e.target_price = px + sgn * rr * std::fabs(px - r.stop);
        e.max_hold = max_hold;
        e.module = r.module;
        ev.push_back(e);
    }
    return ev;
}

}  // namespace cfss::eval_adapter
