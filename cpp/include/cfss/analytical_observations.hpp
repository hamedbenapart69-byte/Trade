#pragma once
// CFSS Analytical Observations v0.3.
// Causal, OHLCV-derived observations only. This module never emits a trade signal.
// Chart geometry and price-action events are descriptive and NOT_CALIBRATED.
#include "cfss/analytical_core.hpp"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace cfss::analytical::v02 {

constexpr const char* kVersion = "analytical-observations-0.3.0";

struct Params {
    double equal_level_tolerance_atr{0.5};
    std::size_t max_lookback_bars{120};
    std::size_t min_swing_separation_bars{5};
    double min_pattern_height_atr{1.0};
    std::size_t retest_window_bars{12};
};

struct Observation {
    std::string type;
    std::string direction{"NONE"};       // BULLISH | BEARISH | NONE
    std::string status{"FORMING"};        // FORMING | CONFIRMED | INVALIDATED
    std::size_t start_idx{};
    std::size_t formed_idx{};
    std::optional<std::size_t> confirmed_idx;
    std::optional<std::size_t> invalidated_idx;
    double reference_level{};
    double invalidation_level{};
    std::string evidence_group;
    std::string measurement_class{"OHLCV_DERIVED_PROXY"};
};

struct Result {
    std::string data_status{"OK"};        // OK | INVALID | INSUFFICIENT
    std::string data_error;
    std::size_t bars_used{};
    std::int64_t as_of_ms{};
    std::int64_t latest_bar_ms{};
    std::string input_fingerprint;
    std::vector<Observation> chart_patterns;
    std::vector<Observation> price_action;
    std::vector<Evidence> fused_evidence;
    std::string evidence_verdict{"INSUFFICIENT_EVIDENCE"};
};

namespace detail {

inline std::string observation_fingerprint(const std::string& core_fingerprint, const Params& p) {
    std::uint64_t hash = 14695981039346656037ULL;
    auto mix_byte = [&hash](unsigned char value) {
        hash ^= static_cast<std::uint64_t>(value);
        hash *= 1099511628211ULL;
    };
    auto mix_u64 = [&mix_byte](std::uint64_t value) {
        for (int byte = 0; byte < 8; ++byte) {
            mix_byte(static_cast<unsigned char>(value & 0xffULL));
            value >>= 8U;
        }
    };
    for (const char ch : core_fingerprint) mix_byte(static_cast<unsigned char>(ch));
    mix_u64(std::bit_cast<std::uint64_t>(p.equal_level_tolerance_atr));
    mix_u64(static_cast<std::uint64_t>(p.max_lookback_bars));
    mix_u64(static_cast<std::uint64_t>(p.min_swing_separation_bars));
    mix_u64(std::bit_cast<std::uint64_t>(p.min_pattern_height_atr));
    mix_u64(static_cast<std::uint64_t>(p.retest_window_bars));
    std::ostringstream out;
    out << std::hex << std::setw(16) << std::setfill('0') << hash;
    return out.str();
}

inline bool valid_params(const Params& p) {
    return std::isfinite(p.equal_level_tolerance_atr) &&
           p.equal_level_tolerance_atr > 0.0 &&
           p.equal_level_tolerance_atr <= 2.0 &&
           p.max_lookback_bars >= 20 && p.max_lookback_bars <= 1000 &&
           p.min_swing_separation_bars >= 2 && p.min_swing_separation_bars < p.max_lookback_bars &&
           std::isfinite(p.min_pattern_height_atr) &&
           p.min_pattern_height_atr > 0.0 &&
           p.min_pattern_height_atr <= 10.0 &&
           p.retest_window_bars >= 1 && p.retest_window_bars <= 100;
}

inline std::vector<Bar> completed_bars(const std::vector<Bar>& all, std::int64_t as_of) {
    std::vector<Bar> out;
    for (const auto& b : all) if (b.available_at_ms <= as_of) out.push_back(b);
    return out;
}

inline std::string direction_group(const std::string& direction) {
    if (direction == "BULLISH") return "STRUCTURE_DERIVED:U";
    if (direction == "BEARISH") return "STRUCTURE_DERIVED:D";
    return "STRUCTURE_DERIVED:UNCONFIRMED";
}

inline double line_value(double slope, double intercept, double x) {
    return slope * x + intercept;
}

struct Fit {
    double slope{};
    double intercept{};
    double max_abs_error{};
};

inline std::optional<Fit> fit_line(const std::vector<const Swing*>& points) {
    if (points.size() < 2) return std::nullopt;
    double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
    for (const Swing* p : points) {
        const double x = static_cast<double>(p->idx);
        sx += x; sy += p->price; sxx += x * x; sxy += x * p->price;
    }
    const double n = static_cast<double>(points.size());
    const double den = n * sxx - sx * sx;
    if (!std::isfinite(den) || std::abs(den) < 1e-12) return std::nullopt;
    const double slope = (n * sxy - sx * sy) / den;
    const double intercept = (sy - slope * sx) / n;
    double err = 0.0;
    for (const Swing* p : points)
        err = std::max(err, std::abs(p->price - line_value(slope, intercept, static_cast<double>(p->idx))));
    if (!std::isfinite(slope) || !std::isfinite(intercept) || !std::isfinite(err)) return std::nullopt;
    return Fit{slope, intercept, err};
}

inline bool alternating(const Swing& a, const Swing& b, const Swing& c) {
    return a.high != b.high && b.high != c.high && a.high == c.high;
}

struct PatternResolution {
    std::optional<std::size_t> confirmed;
    std::optional<std::size_t> invalidated;
};

inline PatternResolution resolve_fixed_pattern(
    const std::vector<Bar>& bars, std::size_t from, double confirmation_level,
    double invalidation_level, bool bullish) {
    for (std::size_t i = from; i < bars.size(); ++i) {
        const bool invalid = bullish ? bars[i].c < invalidation_level
                                     : bars[i].c > invalidation_level;
        if (invalid) return {std::nullopt, i};
        const bool confirmed = bullish ? bars[i].c > confirmation_level
                                       : bars[i].c < confirmation_level;
        if (!confirmed) continue;
        for (std::size_t j = i + 1; j < bars.size(); ++j) {
            const bool later_invalid = bullish ? bars[j].c < invalidation_level
                                               : bars[j].c > invalidation_level;
            if (later_invalid) return {i, j};
        }
        return {i, std::nullopt};
    }
    return {};
}

inline PatternResolution resolve_line_pattern(
    const std::vector<Bar>& bars, std::size_t from, double slope, double intercept,
    double invalidation_level, bool bullish) {
    for (std::size_t i = from; i < bars.size(); ++i) {
        const double boundary = line_value(slope, intercept, static_cast<double>(i));
        const bool invalid = bullish ? bars[i].c < invalidation_level
                                     : bars[i].c > invalidation_level;
        if (invalid) return {std::nullopt, i};
        const bool confirmed = bullish ? bars[i].c > boundary
                                       : bars[i].c < boundary;
        if (!confirmed) continue;
        for (std::size_t j = i + 1; j < bars.size(); ++j) {
            const bool later_invalid = bullish ? bars[j].c < invalidation_level
                                               : bars[j].c > invalidation_level;
            if (later_invalid) return {i, j};
        }
        return {i, std::nullopt};
    }
    return {};
}

inline PatternResolution resolve_channel_pattern(
    const std::vector<Bar>& bars, std::size_t from, const Fit& upper, const Fit& lower,
    bool bullish) {
    for (std::size_t i = from; i < bars.size(); ++i) {
        const double upper_now = line_value(upper.slope, upper.intercept, static_cast<double>(i));
        const double lower_now = line_value(lower.slope, lower.intercept, static_cast<double>(i));
        if (!std::isfinite(upper_now) || !std::isfinite(lower_now) || upper_now <= lower_now)
            return {std::nullopt, i};
        const bool invalid = bullish ? bars[i].c < lower_now : bars[i].c > upper_now;
        if (invalid) return {std::nullopt, i};
        const bool confirmed = bullish ? bars[i].c > upper_now : bars[i].c < lower_now;
        if (!confirmed) continue;
        for (std::size_t j = i + 1; j < bars.size(); ++j) {
            const double upper_later = line_value(upper.slope, upper.intercept, static_cast<double>(j));
            const double lower_later = line_value(lower.slope, lower.intercept, static_cast<double>(j));
            if ((bullish && bars[j].c < lower_later) ||
                (!bullish && bars[j].c > upper_later))
                return {i, j};
        }
        return {i, std::nullopt};
    }
    return {};
}

inline std::optional<std::size_t> find_line_break(
    const std::vector<Bar>& bars, std::size_t from, double slope, double intercept, bool bearish) {
    for (std::size_t i = from; i < bars.size(); ++i) {
        const double boundary = line_value(slope, intercept, static_cast<double>(i));
        if ((bearish && bars[i].c < boundary) || (!bearish && bars[i].c > boundary)) return i;
    }
    return std::nullopt;
}

inline void add_pattern(
    Result& out, const std::string& type, const std::string& direction,
    std::size_t start, std::size_t formed, const PatternResolution& resolution,
    double reference, double invalidation, std::size_t group_end) {
    const bool has_confirmation = resolution.confirmed.has_value();
    const std::string status = resolution.invalidated ? "INVALIDATED"
        : (has_confirmation ? "CONFIRMED" : "FORMING");
    const std::string actual_direction = has_confirmation ? direction : "NONE";
    const std::string group = direction_group(actual_direction);
    const auto duplicate = std::find_if(out.chart_patterns.begin(), out.chart_patterns.end(),
        [&](const Observation& x) { return x.type == type && x.start_idx == start && x.formed_idx == formed; });
    if (duplicate != out.chart_patterns.end()) return;
    (void)group_end;
    out.chart_patterns.push_back({type, actual_direction, status, start, formed,
        resolution.confirmed, resolution.invalidated, reference, invalidation, group,
        "OHLCV_DERIVED_PROXY"});
}

inline void detect_double_patterns(
    const std::vector<Bar>& bars, const Analysis& core, const Params& p,
    const cfss::analytical::Params& core_params, Result& out) {
    const auto& s = core.swings;
    for (std::size_t i = 0; i + 2 < s.size(); ++i) {
        const Swing& a = s[i]; const Swing& b = s[i + 1]; const Swing& c = s[i + 2];
        if (!alternating(a, b, c)) continue;
        if (c.idx - a.idx > p.max_lookback_bars || bars.size() - 1 - c.idx > p.max_lookback_bars ||
            b.idx - a.idx < p.min_swing_separation_bars ||
            c.idx - b.idx < p.min_swing_separation_bars) continue;
        const auto atr = atr_at(bars, c.confirm_idx, core_params.atr_period);
        if (!atr || *atr <= 0.0) continue;
        const double tolerance = p.equal_level_tolerance_atr * *atr;
        const double height = a.high ? std::min(a.price, c.price) - b.price
                                     : b.price - std::max(a.price, c.price);
        if (std::abs(a.price - c.price) > tolerance ||
            height < p.min_pattern_height_atr * *atr) continue;
        const bool top = a.high;
        const double neckline = b.price;
        const double invalidation = top ? std::max(a.price, c.price)
                                        : std::min(a.price, c.price);
        const auto resolution = resolve_fixed_pattern(
            bars, c.confirm_idx, neckline, invalidation, !top);
        add_pattern(out, top ? "DOUBLE_TOP" : "DOUBLE_BOTTOM",
                    top ? "BEARISH" : "BULLISH", a.idx, c.confirm_idx, resolution,
                    neckline, invalidation, c.idx);
    }
}

inline void detect_head_shoulders(
    const std::vector<Bar>& bars, const Analysis& core, const Params& p,
    const cfss::analytical::Params& core_params, Result& out) {
    const auto& s = core.swings;
    for (std::size_t i = 0; i + 4 < s.size(); ++i) {
        const Swing& ls = s[i]; const Swing& n1 = s[i + 1]; const Swing& head = s[i + 2];
        const Swing& n2 = s[i + 3]; const Swing& rs = s[i + 4];
        const bool top = ls.high && !n1.high && head.high && !n2.high && rs.high;
        const bool bottom = !ls.high && n1.high && !head.high && n2.high && !rs.high;
        if (!top && !bottom) continue;
        if (rs.idx - ls.idx > p.max_lookback_bars || bars.size() - 1 - rs.idx > p.max_lookback_bars ||
            n1.idx - ls.idx < p.min_swing_separation_bars ||
            head.idx - n1.idx < p.min_swing_separation_bars ||
            n2.idx - head.idx < p.min_swing_separation_bars ||
            rs.idx - n2.idx < p.min_swing_separation_bars) continue;
        const auto atr = atr_at(bars, rs.confirm_idx, core_params.atr_period);
        if (!atr || *atr <= 0.0) continue;
        const double tol = p.equal_level_tolerance_atr * *atr;
        const double prominence = top ? head.price - std::max(ls.price, rs.price)
                                      : std::min(ls.price, rs.price) - head.price;
        if (std::abs(ls.price - rs.price) > tol ||
            prominence < p.min_pattern_height_atr * *atr) continue;
        const double dx = static_cast<double>(n2.idx - n1.idx);
        if (dx <= 0.0) continue;
        const double slope = (n2.price - n1.price) / dx;
        const double intercept = n1.price - slope * static_cast<double>(n1.idx);
        const double invalidation = head.price;
        const auto resolution = resolve_line_pattern(
            bars, rs.confirm_idx, slope, intercept, invalidation, bottom);
        const std::size_t reference_idx = resolution.confirmed.value_or(bars.size() - 1);
        const double reference = line_value(slope, intercept, static_cast<double>(reference_idx));
        add_pattern(out, top ? "HEAD_AND_SHOULDERS" : "INVERSE_HEAD_AND_SHOULDERS",
                    top ? "BEARISH" : "BULLISH", ls.idx, rs.confirm_idx, resolution,
                    reference, invalidation, rs.idx);
    }
}

inline std::vector<const Swing*> last_points(
    const std::vector<Swing>& swings, bool high, std::size_t end_idx, std::size_t lookback) {
    std::vector<const Swing*> out;
    for (const auto& s : swings) {
        if (s.high == high && s.idx <= end_idx && end_idx - s.idx <= lookback) out.push_back(&s);
    }
    if (out.size() > 3) out.erase(out.begin(), out.end() - 3);
    return out;
}
inline std::vector<const Swing*> last_points_after_at(
    const std::vector<Swing>& swings, bool high, std::size_t start_idx,
    std::size_t formation_end, std::size_t current_end, std::size_t lookback) {
    std::vector<const Swing*> out;
    for (const auto& s : swings) {
        if (s.high == high && s.idx > start_idx && s.confirm_idx <= formation_end &&
            s.idx <= formation_end && current_end - s.idx <= lookback)
            out.push_back(&s);
    }
    if (out.size() > 3) out.erase(out.begin(), out.end() - 3);
    return out;
}

inline void detect_flags_pennants(
    const std::vector<Bar>& bars, const Analysis& core, const Params& p,
    const cfss::analytical::Params& core_params, Result& out) {
    if (bars.empty() || core.swings.size() < 8U) return;
    const std::size_t end_idx = bars.size() - 1U;
    const std::size_t earliest_formation =
        end_idx > p.max_lookback_bars ? end_idx - p.max_lookback_bars : 0U;
    const auto& swings = core.swings;

    // Search formation snapshots from newest to oldest. This preserves an earlier
    // valid flag/pennant when later swings form during its breakout or invalidation.
    for (std::size_t formation_end = end_idx;; --formation_end) {
        for (std::size_t i = swings.size() - 1U; i > 0U; --i) {
            const Swing& pole_start = swings[i - 1U];
            const Swing& pole_end = swings[i];
            if (pole_start.high == pole_end.high || pole_end.idx <= pole_start.idx ||
                pole_end.confirm_idx >= bars.size() ||
                pole_end.confirm_idx >= formation_end) continue;
            if (end_idx - pole_start.idx > p.max_lookback_bars ||
                pole_end.idx - pole_start.idx > p.max_lookback_bars) continue;

            const bool bullish_pole = !pole_start.high && pole_end.high;
            const double impulse_height = bullish_pole
                ? pole_end.price - pole_start.price
                : pole_start.price - pole_end.price;
            const auto pole_atr = atr_at(bars, pole_end.confirm_idx, core_params.atr_period);
            if (!pole_atr || *pole_atr <= 0.0 ||
                impulse_height < std::max(2.5, p.min_pattern_height_atr) * *pole_atr) continue;

            auto highs = last_points_after_at(
                swings, true, pole_end.idx, formation_end, end_idx, p.max_lookback_bars);
            auto lows = last_points_after_at(
                swings, false, pole_end.idx, formation_end, end_idx, p.max_lookback_bars);
            if (highs.size() != 3U || lows.size() != 3U) continue;
            const std::size_t first = std::min(highs.front()->idx, lows.front()->idx);
            const std::size_t last = std::max(highs.back()->idx, lows.back()->idx);
            const std::size_t formed = std::max(highs.back()->confirm_idx, lows.back()->confirm_idx);
            if (formed != formation_end || last <= pole_end.idx ||
                last - first < p.min_swing_separation_bars * 2U) continue;

            const auto atr = atr_at(bars, formed, core_params.atr_period);
            if (!atr || *atr <= 0.0) continue;
            const auto upper = fit_line(highs);
            const auto lower = fit_line(lows);
            if (!upper || !lower) continue;
            const double tolerance = p.equal_level_tolerance_atr * *atr;
            if (upper->max_abs_error > tolerance || lower->max_abs_error > tolerance) continue;

            const double x0 = static_cast<double>(first), x1 = static_cast<double>(last);
            const double width0 = line_value(upper->slope, upper->intercept, x0) -
                                  line_value(lower->slope, lower->intercept, x0);
            const double width1 = line_value(upper->slope, upper->intercept, x1) -
                                  line_value(lower->slope, lower->intercept, x1);
            if (width0 <= 0.0 || width1 <= 0.0 ||
                width0 > 0.6 * impulse_height || width1 > 0.6 * impulse_height) continue;

            double consolidation_low = lows.front()->price;
            double consolidation_high = highs.front()->price;
            for (const Swing* point : lows) consolidation_low = std::min(consolidation_low, point->price);
            for (const Swing* point : highs) consolidation_high = std::max(consolidation_high, point->price);
            const bool retracement_ok = bullish_pole
                ? consolidation_low >= pole_end.price - 0.5 * impulse_height
                : consolidation_high <= pole_end.price + 0.5 * impulse_height;
            if (!retracement_ok) continue;

            const double span = std::max(1.0, x1 - x0);
            const double slope_eps = tolerance / span;
            const double parallel_eps = 1.5 * slope_eps;
            const bool parallel_channel =
                std::abs(upper->slope - lower->slope) <= parallel_eps &&
                width1 <= width0 * 1.2 && width1 >= width0 * 0.4;
            std::string type;
            if (bullish_pole && upper->slope < -slope_eps && lower->slope < -slope_eps &&
                parallel_channel) {
                type = "BULLISH_FLAG";
            } else if (!bullish_pole && upper->slope > slope_eps && lower->slope > slope_eps &&
                       parallel_channel) {
                type = "BEARISH_FLAG";
            } else if (upper->slope < -slope_eps && lower->slope > slope_eps &&
                       width1 <= width0 * 0.75) {
                type = bullish_pole ? "BULLISH_PENNANT" : "BEARISH_PENNANT";
            } else {
                continue;
            }

            const auto resolution = resolve_channel_pattern(bars, formed, *upper, *lower, bullish_pole);
            const std::size_t level_idx = resolution.confirmed.value_or(end_idx);
            const double upper_level = line_value(upper->slope, upper->intercept, static_cast<double>(level_idx));
            const double lower_level = line_value(lower->slope, lower->intercept, static_cast<double>(level_idx));
            add_pattern(out, type, bullish_pole ? "BULLISH" : "BEARISH",
                        pole_start.idx, formed, resolution,
                        bullish_pole ? upper_level : lower_level,
                        bullish_pole ? lower_level : upper_level, last);
            return; // latest causally formed, best-supported candidate only
        }
        if (formation_end == earliest_formation) break;
    }
}

inline void detect_converging_patterns(
    const std::vector<Bar>& bars, const Analysis& core, const Params& p,
    const cfss::analytical::Params& core_params, Result& out) {
    if (bars.empty()) return;
    const std::size_t end_idx = bars.size() - 1;
    auto highs = last_points(core.swings, true, end_idx, p.max_lookback_bars);
    auto lows  = last_points(core.swings, false, end_idx, p.max_lookback_bars);
    if (highs.size() != 3 || lows.size() != 3) return;
    const std::size_t first = std::min(highs.front()->idx, lows.front()->idx);
    const std::size_t last = std::max(highs.back()->idx, lows.back()->idx);
    const std::size_t formed = std::max({highs.back()->confirm_idx, lows.back()->confirm_idx});
    if (last - first < p.min_swing_separation_bars * 2 || formed >= bars.size()) return;
    const auto atr = atr_at(bars, formed, core_params.atr_period);
    if (!atr || *atr <= 0.0) return;
    const auto upper = fit_line(highs);
    const auto lower = fit_line(lows);
    if (!upper || !lower) return;
    const double tol = p.equal_level_tolerance_atr * *atr;
    if (upper->max_abs_error > tol || lower->max_abs_error > tol) return;
    const double x0 = static_cast<double>(first), x1 = static_cast<double>(last);
    const double width0 = line_value(upper->slope, upper->intercept, x0) -
                          line_value(lower->slope, lower->intercept, x0);
    const double width1 = line_value(upper->slope, upper->intercept, x1) -
                          line_value(lower->slope, lower->intercept, x1);
    if (width0 <= 0.0 || width1 <= 0.0 || width1 >= width0) return;
    const double span = std::max(1.0, x1 - x0);
    const double slope_eps = tol / span;
    std::string type;
    if (upper->slope < -slope_eps && lower->slope > slope_eps) type = "SYMMETRICAL_TRIANGLE";
    else if (std::abs(upper->slope) <= slope_eps && lower->slope > slope_eps) type = "ASCENDING_TRIANGLE";
    else if (upper->slope < -slope_eps && std::abs(lower->slope) <= slope_eps) type = "DESCENDING_TRIANGLE";
    else if (upper->slope > slope_eps && lower->slope > upper->slope + slope_eps) type = "RISING_WEDGE";
    else if (lower->slope < -slope_eps && upper->slope < lower->slope - slope_eps) type = "FALLING_WEDGE";
    else return;
    if (type == "SYMMETRICAL_TRIANGLE") {
        const bool already_classified_as_pennant = std::any_of(
            out.chart_patterns.begin(), out.chart_patterns.end(), [&](const Observation& item) {
                return item.formed_idx == formed &&
                    (item.type == "BULLISH_PENNANT" || item.type == "BEARISH_PENNANT");
            });
        if (already_classified_as_pennant) return;
    }
    const auto break_up = find_line_break(bars, formed, upper->slope, upper->intercept, false);
    const auto break_down = find_line_break(bars, formed, lower->slope, lower->intercept, true);
    std::optional<std::size_t> confirmed;
    std::optional<std::size_t> invalidated;
    std::string direction = "NONE";
    if (break_up && (!break_down || *break_up < *break_down)) {
        confirmed = break_up; direction = "BULLISH";
    } else if (break_down) {
        confirmed = break_down; direction = "BEARISH";
    }
    if (confirmed) {
        for (std::size_t i = *confirmed + 1; i < bars.size(); ++i) {
            const double upper_now = line_value(upper->slope, upper->intercept, static_cast<double>(i));
            const double lower_now = line_value(lower->slope, lower->intercept, static_cast<double>(i));
            if ((direction == "BULLISH" && bars[i].c < lower_now) ||
                (direction == "BEARISH" && bars[i].c > upper_now)) {
                invalidated = i;
                break;
            }
        }
    }
    const std::size_t level_idx = confirmed.value_or(end_idx);
    const double upper_at_level = line_value(upper->slope, upper->intercept, static_cast<double>(level_idx));
    const double lower_at_level = line_value(lower->slope, lower->intercept, static_cast<double>(level_idx));
    const double reference = direction == "BEARISH" ? lower_at_level : upper_at_level;
    const double opposite_boundary = direction == "BEARISH" ? upper_at_level : lower_at_level;
    add_pattern(out, type, direction, first, formed, {confirmed, invalidated},
                reference, opposite_boundary, last);
}

inline void add_price_action(
    Result& out, const std::string& type, const std::string& direction,
    std::size_t start, std::size_t confirmed, double level, std::size_t swing_idx) {
    (void)swing_idx;
    const std::string group = direction_group(direction);
    const auto duplicate = std::find_if(out.price_action.begin(), out.price_action.end(),
        [&](const Observation& x) { return x.type == type && x.confirmed_idx == confirmed && x.evidence_group == group; });
    if (duplicate != out.price_action.end()) return;
    out.price_action.push_back({type, direction, "CONFIRMED", start, confirmed, confirmed,
                                std::nullopt, level, level, group, "OHLCV_DERIVED_PROXY"});
}

struct BreakState {
    bool active{};
    bool bullish{};
    bool retest_reported{};
    bool acceptance_reported{};
    std::size_t breakout_idx{};
    std::size_t swing_idx{};
    double level{};
};

inline void detect_price_action(
    const std::vector<Bar>& bars, const Analysis& core, const Params& p,
    const cfss::analytical::Params& core_params, Result& out) {
    const std::size_t emit_start = bars.size() > p.max_lookback_bars ? bars.size() - p.max_lookback_bars : 1;
    const Swing* active_high = nullptr;
    const Swing* active_low = nullptr;
    std::size_t next_swing = 0;
    bool high_broken = false, low_broken = false;
    bool high_swept = false, low_swept = false;
    BreakState up, down;
    for (std::size_t t = 1; t < bars.size(); ++t) {
        while (next_swing < core.swings.size() && core.swings[next_swing].confirm_idx < t) {
            const Swing& s = core.swings[next_swing++];
            if (s.high) { active_high = &s; high_broken = false; high_swept = false; }
            else { active_low = &s; low_broken = false; low_swept = false; }
        }
        const Bar& prev = bars[t - 1];
        const Bar& cur = bars[t];
        const auto atr = atr_at(bars, t, core_params.atr_period);
        if (!atr || *atr <= 0.0) continue;
        const double tol = p.equal_level_tolerance_atr * *atr;

        if (active_high && !high_swept && cur.h > active_high->price && cur.c < active_high->price) {
            high_swept = true;
            if (t >= emit_start) add_price_action(out, "SWEEP_RECLAIM_HIGH", "BEARISH", active_high->idx, t,
                             active_high->price, active_high->idx);
        }
        if (active_low && !low_swept && cur.l < active_low->price && cur.c > active_low->price) {
            low_swept = true;
            if (t >= emit_start) add_price_action(out, "SWEEP_RECLAIM_LOW", "BULLISH", active_low->idx, t,
                             active_low->price, active_low->idx);
        }
        if (active_high && !high_broken && prev.c <= active_high->price && cur.c > active_high->price) {
            high_broken = true; up = {true, true, false, false, t, active_high->idx, active_high->price};
            if (t >= emit_start) add_price_action(out, "BREAKOUT_UP", "BULLISH", active_high->idx, t,
                             active_high->price, active_high->idx);
        }
        if (active_low && !low_broken && prev.c >= active_low->price && cur.c < active_low->price) {
            low_broken = true; down = {true, false, false, false, t, active_low->idx, active_low->price};
            if (t >= emit_start) add_price_action(out, "BREAKOUT_DOWN", "BEARISH", active_low->idx, t,
                             active_low->price, active_low->idx);
        }

        auto follow = [&](BreakState& state) {
            if (!state.active || t <= state.breakout_idx) return;
            if (t - state.breakout_idx > p.retest_window_bars) { state.active = false; return; }
            if (state.bullish) {
                if (cur.c < state.level) {
                    if (t >= emit_start) add_price_action(out, "FAILED_BREAKOUT", "BEARISH", state.swing_idx, t, state.level, state.swing_idx);
                    state.active = false; return;
                }
                if (!state.retest_reported && cur.l <= state.level + tol && cur.l >= state.level - tol && cur.c > state.level) {
                    if (t >= emit_start) add_price_action(out, "BREAKOUT_RETEST_HOLD", "BULLISH", state.swing_idx, t, state.level, state.swing_idx);
                    state.retest_reported = true;
                }
                if (!state.acceptance_reported && prev.c > state.level && cur.c > state.level) {
                    if (t >= emit_start) add_price_action(out, "ACCEPTANCE_ABOVE_LEVEL", "BULLISH", state.swing_idx, t, state.level, state.swing_idx);
                    state.acceptance_reported = true;
                }
            } else {
                if (cur.c > state.level) {
                    if (t >= emit_start) add_price_action(out, "FAILED_BREAKOUT", "BULLISH", state.swing_idx, t, state.level, state.swing_idx);
                    state.active = false; return;
                }
                if (!state.retest_reported && cur.h >= state.level - tol && cur.h <= state.level + tol && cur.c < state.level) {
                    if (t >= emit_start) add_price_action(out, "BREAKOUT_RETEST_HOLD", "BEARISH", state.swing_idx, t, state.level, state.swing_idx);
                    state.retest_reported = true;
                }
                if (!state.acceptance_reported && prev.c < state.level && cur.c < state.level) {
                    if (t >= emit_start) add_price_action(out, "ACCEPTANCE_BELOW_LEVEL", "BEARISH", state.swing_idx, t, state.level, state.swing_idx);
                    state.acceptance_reported = true;
                }
            }
        };
        follow(up); follow(down);

        const double range = cur.h - cur.l;
        if (range > 0.0) {
            const double body_ratio = std::abs(cur.c - cur.o) / range;
            const double true_range = std::max({range, std::abs(cur.h - prev.c), std::abs(cur.l - prev.c)});
            if (t >= emit_start && true_range >= 1.5 * *atr && body_ratio >= 0.6) {
                const std::string direction = cur.c > cur.o ? "BULLISH" : (cur.c < cur.o ? "BEARISH" : "NONE");
                if (direction != "NONE") {
                    const std::string group = "PRICE_EVENT:" + std::to_string(t) + (direction == "BULLISH" ? "U" : "D");
                    out.price_action.push_back({"IMPULSE_BAR", direction, "CONFIRMED", t, t, t,
                                                std::nullopt, cur.c, cur.c, group, "OHLCV_DERIVED_PROXY"});
                }
            }
        }
    }
}

} // namespace detail

inline void fuse_observations(const Analysis& core, Result& out) {
    out.fused_evidence = core.evidence;
    for (const auto& p : out.chart_patterns) {
        if (p.status != "CONFIRMED" || p.direction == "NONE" || !p.confirmed_idx) continue;
        out.fused_evidence.push_back({
            "chart_pattern", p.type, p.direction, p.evidence_group,
            p.start_idx, *p.confirmed_idx, 0.0
        });
    }
    for (const auto& p : out.price_action) {
        if (p.status != "CONFIRMED" || p.direction == "NONE" || !p.confirmed_idx) continue;
        const std::string group = p.type == "IMPULSE_BAR"
            ? p.evidence_group : detail::direction_group(p.direction);
        out.fused_evidence.push_back({
            "price_action", p.type, p.direction, group,
            p.start_idx, *p.confirmed_idx, 0.0
        });
    }
    out.evidence_verdict = cfss::analytical::fuse_verdict(out.fused_evidence);
}

inline Result analyze(
    const std::vector<Bar>& all, const Analysis& core,
    std::int64_t as_of_ms, const Params& p,
    const cfss::analytical::Params& core_params) {
    Result out;
    out.as_of_ms = as_of_ms;
    if (!detail::valid_params(p)) {
        out.data_status = "INVALID"; out.data_error = "INVALID_OBSERVATION_PARAMS"; return out;
    }
    if (core.data_status != "OK") {
        out.data_status = core.data_status; out.data_error = "CORE_NOT_READY"; return out;
    }
    const auto bars = detail::completed_bars(all, as_of_ms);
    out.bars_used = bars.size();
    if (bars.size() != core.bars_used || bars.empty() ||
        core.as_of_ms != as_of_ms || core.latest_bar_ms != bars.back().open_ms) {
        out.data_status = "INVALID"; out.data_error = "CORE_INPUT_MISMATCH"; return out;
    }
    // Recompute the deterministic base analysis to reject same-length but altered input.
    const Analysis replay = cfss::analytical::analyze(all, as_of_ms, core_params);
    if (replay.input_fingerprint != core.input_fingerprint ||
        cfss::analytical::to_json(replay, "", "") != cfss::analytical::to_json(core, "", "")) {
        out.data_status = "INVALID"; out.data_error = "CORE_INPUT_MISMATCH"; return out;
    }
    for (std::size_t i = 0; i < bars.size(); ++i) {
        if (!finite_bar(bars[i]) || (i > 0 && bars[i].open_ms <= bars[i - 1].open_ms)) {
            out.data_status = "INVALID"; out.data_error = "INVALID_OR_UNORDERED_BAR"; return out;
        }
    }
    if (bars.size() < 60) {
        out.data_status = "INSUFFICIENT"; out.data_error = "MINIMUM_HISTORY_60_BARS"; return out;
    }
    out.latest_bar_ms = bars.back().open_ms;
    out.input_fingerprint = detail::observation_fingerprint(core.input_fingerprint, p);
    detail::detect_double_patterns(bars, core, p, core_params, out);
    detail::detect_head_shoulders(bars, core, p, core_params, out);
    detail::detect_flags_pennants(bars, core, p, core_params, out);
    detail::detect_converging_patterns(bars, core, p, core_params, out);
    detail::detect_price_action(bars, core, p, core_params, out);
    fuse_observations(core, out);
    std::stable_sort(out.chart_patterns.begin(), out.chart_patterns.end(),
        [](const Observation& a, const Observation& b) {
            if (a.formed_idx != b.formed_idx) return a.formed_idx < b.formed_idx;
            return a.type < b.type;
        });
    std::stable_sort(out.price_action.begin(), out.price_action.end(),
        [](const Observation& a, const Observation& b) {
            if (a.confirmed_idx != b.confirmed_idx) return a.confirmed_idx < b.confirmed_idx;
            return a.type < b.type;
        });
    return out;
}

inline nlohmann::json to_json(
    const Result& r, const cfss::analytical::Analysis& core,
    const std::string& symbol, const std::string& timeframe) {
    using J = nlohmann::json;
    auto serialize = [](const Observation& o) {
        J j = {
            {"type", o.type}, {"direction", o.direction}, {"status", o.status},
            {"start_idx", o.start_idx}, {"formed_idx", o.formed_idx},
            {"confirmed_idx", o.confirmed_idx ? J(*o.confirmed_idx) : J(nullptr)},
            {"invalidated_idx", o.invalidated_idx ? J(*o.invalidated_idx) : J(nullptr)},
            {"reference_level", o.reference_level}, {"invalidation_level", o.invalidation_level},
            {"evidence_group", o.evidence_group}, {"measurement_class", o.measurement_class}
        };
        return j;
    };
    J patterns = J::array(), pa = J::array();
    J bullish = J::array(), bearish = J::array();
    for (const auto& x : r.chart_patterns) patterns.push_back(serialize(x));
    for (const auto& x : r.price_action) pa.push_back(serialize(x));
    for (const auto& e : r.fused_evidence) {
        J item = {
            {"module", e.module}, {"category", e.category},
            {"independent_group", e.group}, {"detected_idx", e.detect_idx},
            {"confirmed_idx", e.confirm_idx}, {"strength", e.strength}
        };
        if (e.direction == "BULLISH") bullish.push_back(std::move(item));
        else if (e.direction == "BEARISH") bearish.push_back(std::move(item));
    }
    J swings = J::array(), events = J::array(), candles = J::array();
    const std::size_t swing_start = core.swings.size() > 20 ? core.swings.size() - 20 : 0;
    for (std::size_t i = swing_start; i < core.swings.size(); ++i) {
        const auto& s = core.swings[i];
        swings.push_back({
            {"type", s.high ? "HIGH" : "LOW"}, {"label", s.label},
            {"pivot_idx", s.idx}, {"confirmed_at_idx", s.confirm_idx},
            {"price", s.price}, {"measurement_class", "OHLCV_DERIVED_PROXY"}
        });
    }
    const std::size_t event_start = core.events.size() > 10 ? core.events.size() - 10 : 0;
    for (std::size_t i = event_start; i < core.events.size(); ++i) {
        const auto& e = core.events[i];
        events.push_back({
            {"type", e.type}, {"bullish", e.bullish}, {"idx", e.idx},
            {"broken_swing_idx", e.swing_idx}, {"level", e.level},
            {"status", "CONFIRMED"}, {"measurement_class", "OHLCV_DERIVED_PROXY"}
        });
    }
    for (const auto& c : core.candles) {
        candles.push_back({
            {"name", c.name}, {"bias", c.bias}, {"strength", c.strength},
            {"context", c.context}, {"contextual", c.contextual},
            {"measurement_class", "OHLCV_DERIVED_PROXY"}
        });
    }
    const J core_summary = {
        {"schema", "cfss.analytical_core_summary.v1"},
        {"engine_version", cfss::analytical::kEngineVersion},
        {"data_status", core.data_status},
        {"data_error", core.data_error.empty() ? J(nullptr) : J(core.data_error)},
        {"bars_used", core.bars_used},
        {"latest_bar_open_ms", core.latest_bar_ms},
        {"input_fingerprint", core.input_fingerprint.empty() ? J(nullptr) : J(core.input_fingerprint)},
        {"market_structure_state", core.structure_state},
        {"market_regime", {
            {"label", core.regime}, {"reason", core.regime_reason},
            {"calibration_status", "NOT_CALIBRATED"}
        }},
        {"swings_total_count", core.swings.size()},
        {"swings_returned_count", swings.size()},
        {"swings_truncated", core.swings.size() > swings.size()},
        {"swings", swings},
        {"structural_events_total_count", core.events.size()},
        {"structural_events_returned_count", events.size()},
        {"structural_events_truncated", core.events.size() > events.size()},
        {"structural_events", events},
        {"candlestick_patterns", candles},
        {"verdict", core.verdict},
        {"missing_data", core.missing_data},
        {"measurement_class", "OHLCV_DERIVED_PROXY"},
        {"source_provenance_status", "UNAVAILABLE"},
        {"calibration_status", "NOT_CALIBRATED"}
    };
    const auto groups = cfss::analytical::independent_group_counts(r.fused_evidence);
    return {
        {"schema", "cfss.analytical_observations.v1"},
        {"engine_version", kVersion}, {"symbol", symbol}, {"timeframe", timeframe},
        {"analysis_timestamp_ms", r.as_of_ms}, {"latest_bar_open_ms", r.latest_bar_ms},
        {"data_status", r.data_status},
        {"data_error", r.data_error.empty() ? J(nullptr) : J(r.data_error)},
        {"bars_used", r.bars_used},
        {"input_fingerprint", r.input_fingerprint.empty() ? J(nullptr) : J(r.input_fingerprint)},
        {"core_summary", core_summary},
        {"chart_patterns", patterns},
        {"price_action_observations", pa},
        {"bullish_evidence", bullish}, {"bearish_evidence", bearish},
        {"independent_group_count", {{"bullish", groups.first}, {"bearish", groups.second}}},
        {"evidence_verdict", r.evidence_verdict},
        {"measurement_class", "OHLCV_DERIVED_PROXY"},
        {"source_provenance_status", "UNAVAILABLE"},
        {"calibration_status", "NOT_CALIBRATED"},
        {"analytical_score", nullptr}, {"actionable", false},
        {"trade_execution_allowed", false}
    };
}

} // namespace cfss::analytical::v02
