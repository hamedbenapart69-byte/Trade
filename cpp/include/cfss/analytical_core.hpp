#pragma once
// Analytical Core v0.3 (research foundation). Produces observations/evidence only: never a signal.
// Implemented here: causal swings, HH/HL/LH/LL, BOS/CHoCH, single- and multi-candle
// geometry, descriptive regime, correlated-evidence-aware fusion and versioned JSON.
// The separate analytical_observations module implements chart patterns and price-action events.
// NOT implemented yet: multi-timeframe aggregation, liquidity-zone modelling, derivatives/OI/funding
// fusion, calibrated predictive value, historical validation and ablation.
// All thresholds below are descriptive and NOT_CALIBRATED / NOT_VALIDATED.
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <iomanip>
#include <sstream>
#include <nlohmann/json.hpp>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace cfss::analytical {

constexpr const char* kEngineVersion = "analytical-core-0.3.0";

struct Bar {
    std::int64_t open_ms{};
    std::int64_t available_at_ms{};  // candle close time; bar unusable before this
    double o{}, h{}, l{}, c{}, v{};
};

struct Params {
    std::size_t swing_k{3};          // confirmation bars on each side
    std::size_t atr_period{14};
    double context_atr_distance{0.5};
    std::int64_t interval_ms{0};     // required expected candle interval; zero is invalid
};

struct Swing {
    bool high{};
    std::size_t idx{}, confirm_idx{};
    double price{};
    std::string label;  // HH HL LH LL or FIRST
};

struct StructureEvent {
    std::string type;  // BOS | CHOCH
    bool bullish{};
    std::size_t idx{}, swing_idx{};
    double level{};
};

struct CandlePattern {
    std::string name;
    int bias{};            // +1 bullish, -1 bearish, 0 neutral
    double strength{};     // range/ATR clipped to [0,1]; NOT calibrated
    std::string context;   // AT_SWING_LOW | AT_SWING_HIGH | NONE
    bool contextual{};     // directional use requires context
};

struct Evidence {
    std::string module, category, direction, group;
    std::size_t detect_idx{}, confirm_idx{};
    double strength{};
};

struct Analysis {
    std::string data_status{"OK"};  // OK | INVALID | INSUFFICIENT
    std::string data_error;
    std::size_t bars_used{};
    std::vector<Swing> swings;
    std::vector<StructureEvent> events;
    std::string structure_state{"UNDEFINED"};
    std::string regime{"UNCERTAIN"};
    std::string regime_reason;
    std::vector<CandlePattern> candles;
    std::vector<Evidence> evidence;
    std::string verdict{"INSUFFICIENT_EVIDENCE"};
    std::vector<std::string> missing_data;
    std::int64_t as_of_ms{}, latest_bar_ms{};
    std::string input_fingerprint;
};

inline bool finite_bar(const Bar& b) {
    return std::isfinite(b.o) && std::isfinite(b.h) && std::isfinite(b.l) && std::isfinite(b.c) &&
           std::isfinite(b.v) && b.v >= 0.0 && b.h >= b.l && b.o <= b.h && b.o >= b.l && b.c <= b.h && b.c >= b.l && b.l > 0.0;
}

// Stable FNV-1a fingerprint of the exact completed input prefix and as-of boundary.
inline std::string input_fingerprint(const std::vector<Bar>& bars, std::int64_t as_of_ms, const Params& p) {
    std::uint64_t hash = 14695981039346656037ULL;
    auto mix_u64 = [&hash](std::uint64_t value) {
        for (int byte = 0; byte < 8; ++byte) {
            hash ^= (value & 0xffULL);
            hash *= 1099511628211ULL;
            value >>= 8U;
        }
    };
    mix_u64(static_cast<std::uint64_t>(as_of_ms));
    mix_u64(static_cast<std::uint64_t>(bars.size()));
    mix_u64(static_cast<std::uint64_t>(p.swing_k));
    mix_u64(static_cast<std::uint64_t>(p.atr_period));
    mix_u64(std::bit_cast<std::uint64_t>(p.context_atr_distance));
    mix_u64(static_cast<std::uint64_t>(p.interval_ms));
    for (const auto& b : bars) {
        mix_u64(static_cast<std::uint64_t>(b.open_ms));
        mix_u64(static_cast<std::uint64_t>(b.available_at_ms));
        mix_u64(std::bit_cast<std::uint64_t>(b.o));
        mix_u64(std::bit_cast<std::uint64_t>(b.h));
        mix_u64(std::bit_cast<std::uint64_t>(b.l));
        mix_u64(std::bit_cast<std::uint64_t>(b.c));
        mix_u64(std::bit_cast<std::uint64_t>(b.v));
    }
    std::ostringstream out;
    out << std::hex << std::setw(16) << std::setfill('0') << hash;
    return out.str();
}

// Wilder ATR at index t; nullopt if not enough history. Causal.
inline std::optional<double> atr_at(const std::vector<Bar>& b, std::size_t t, std::size_t p) {
    if (p == 0 || t < p) return std::nullopt;
    auto tr = [&](std::size_t i) {
        return std::max({b[i].h - b[i].l, std::abs(b[i].h - b[i - 1].c), std::abs(b[i].l - b[i - 1].c)});
    };
    double a = 0.0;
    for (std::size_t i = 1; i <= p; ++i) a += tr(i);
    a /= static_cast<double>(p);
    for (std::size_t i = p + 1; i <= t; ++i) a = (a * static_cast<double>(p - 1) + tr(i)) / static_cast<double>(p);
    return a;
}

// Pivots confirmed with k bars on both sides. Result for a prefix equals the
// prefix of the result for a longer series (non-repainting).
inline std::vector<Swing> detect_swings(const std::vector<Bar>& b, std::size_t k) {
    std::vector<Swing> s;
    if (k == 0 || b.size() < 2 * k + 1) return s;
    for (std::size_t i = k; i + k < b.size(); ++i) {
        bool ph = true, pl = true;
        for (std::size_t j = 1; j <= k; ++j) {
            if (!(b[i].h > b[i - j].h) || !(b[i].h >= b[i + j].h)) ph = false;
            if (!(b[i].l < b[i - j].l) || !(b[i].l <= b[i + j].l)) pl = false;
        }
        if (ph) s.push_back({true, i, i + k, b[i].h, ""});
        if (pl) s.push_back({false, i, i + k, b[i].l, ""});
    }
    std::stable_sort(s.begin(), s.end(), [](const Swing& a, const Swing& c) { return a.confirm_idx < c.confirm_idx; });
    return s;
}

inline void label_swings(std::vector<Swing>& s) {
    const Swing* ph = nullptr;
    const Swing* pl = nullptr;
    for (auto& x : s) {
        if (x.high) { x.label = !ph ? "FIRST" : (x.price > ph->price ? "HH" : (x.price < ph->price ? "LH" : "EQH")); ph = &x; }
        else        { x.label = !pl ? "FIRST" : (x.price > pl->price ? "HL" : (x.price < pl->price ? "LL" : "EQL")); pl = &x; }
    }
}

inline std::string trend_from_labels(const std::string& lh, const std::string& ll) {
    if (lh.empty() || ll.empty() || lh == "FIRST" || ll == "FIRST") return "UNDEFINED";
    if (lh == "HH" && ll == "HL") return "UPTREND";
    if (lh == "LH" && ll == "LL") return "DOWNTREND";
    return "TRANSITION";
}

// Correlated evidence shares a group; verdict counts groups, never raw items.
inline std::string fuse_verdict(const std::vector<Evidence>& ev) {
    std::set<std::string> bull, bear;
    for (const auto& e : ev) {
        if (e.group.empty()) continue;
        if (e.direction == "BULLISH") bull.insert(e.group);
        else if (e.direction == "BEARISH") bear.insert(e.group);
    }
    if (!bull.empty() && !bear.empty()) return "CONFLICTING_EVIDENCE";
    if (!bull.empty()) return "BULLISH_EVIDENCE";
    if (!bear.empty()) return "BEARISH_EVIDENCE";
    return "INSUFFICIENT_EVIDENCE";
}
inline std::pair<std::size_t, std::size_t> independent_group_counts(const std::vector<Evidence>& ev) {
    std::set<std::string> bull, bear;
    for (const auto& e : ev) {
        if (e.group.empty()) continue;
        if (e.direction == "BULLISH") bull.insert(e.group);
        else if (e.direction == "BEARISH") bear.insert(e.group);
    }
    return {bull.size(), bear.size()};
}

inline Analysis analyze(const std::vector<Bar>& all, std::int64_t as_of_ms, const Params& p = {}) {
    Analysis a;
    a.as_of_ms = as_of_ms;
    std::vector<Bar> b;
    for (const auto& x : all) if (x.available_at_ms <= as_of_ms) b.push_back(x);  // drop incomplete candles
    a.bars_used = b.size();
    if (p.swing_k == 0 || p.atr_period == 0 ||
        !std::isfinite(p.context_atr_distance) || p.context_atr_distance <= 0.0 ||
        p.context_atr_distance > 10.0) {
        a.data_status = "INVALID"; a.data_error = "INVALID_PARAMS"; return a;
    }
    if (p.interval_ms <= 0) {
        a.data_status = "INVALID"; a.data_error = "EXPECTED_INTERVAL_REQUIRED"; return a;
    }
    for (std::size_t i = 0; i < b.size(); ++i) {
        if (!finite_bar(b[i])) { a.data_status = "INVALID"; a.data_error = "NON_FINITE_OR_INCONSISTENT_BAR"; return a; }
        if (i > 0 && b[i].open_ms <= b[i - 1].open_ms) { a.data_status = "INVALID"; a.data_error = "DUPLICATE_OR_UNORDERED_BAR"; return a; }
    }
    if (b.empty()) { a.data_status = "INSUFFICIENT"; a.missing_data.push_back("ohlcv"); return a; }
    // Timing integrity: a bar can never be available before its own close, and the series
    // must be evenly spaced (gaps, including ones created by dropping incomplete bars, fail closed).
    const std::int64_t interval = p.interval_ms;
    for (std::size_t i = 0; i < b.size(); ++i) {
        if (b[i].open_ms < 0 || b[i].available_at_ms <= 0 ||
            b[i].open_ms > std::numeric_limits<std::int64_t>::max() - interval) {
            a.data_status = "INVALID"; a.data_error = "INVALID_OR_OVERFLOWING_TIMESTAMP"; return a;
        }
        if (b[i].available_at_ms < b[i].open_ms + interval) {
            a.data_status = "INVALID"; a.data_error = "AVAILABLE_BEFORE_CANDLE_CLOSE"; return a;
        }
        if (i > 0 && b[i].open_ms - b[i - 1].open_ms != interval) {
            a.data_status = "INVALID"; a.data_error = "GAP_OR_IRREGULAR_SPACING"; return a;
        }
    }
    a.input_fingerprint = input_fingerprint(b, as_of_ms, p);
    a.latest_bar_ms = b.back().open_ms;
    if (b.size() < 60) { a.data_status = "INSUFFICIENT"; a.missing_data.push_back("ohlcv_history_min_60_bars"); }

    a.swings = detect_swings(b, p.swing_k);
    label_swings(a.swings);

    // Structure walk: swings become usable only at confirm_idx.
    std::size_t next = 0;
    std::string last_h, last_l, trend = "UNDEFINED";
    const Swing* act_h = nullptr; const Swing* act_l = nullptr;
    bool h_broken = false, l_broken = false;
    for (std::size_t t = 0; t < b.size(); ++t) {
        while (next < a.swings.size() && a.swings[next].confirm_idx <= t) {
            const Swing& s = a.swings[next++];
            if (s.high) { last_h = s.label; act_h = &s; h_broken = false; }
            else        { last_l = s.label; act_l = &s; l_broken = false; }
            trend = trend_from_labels(last_h, last_l);
        }
        if (act_h && !h_broken && b[t].c > act_h->price) {
            h_broken = true;
            a.events.push_back({trend == "DOWNTREND" ? "CHOCH" : "BOS", true, t, act_h->idx, act_h->price});
        }
        if (act_l && !l_broken && b[t].c < act_l->price) {
            l_broken = true;
            a.events.push_back({trend == "UPTREND" ? "CHOCH" : "BOS", false, t, act_l->idx, act_l->price});
        }
    }
    a.structure_state = trend;

    const std::size_t n = b.size();
    const auto atr = atr_at(b, n - 1, p.atr_period);
    if (!atr || *atr <= 0.0) { a.missing_data.push_back("atr"); }

    // Candle geometry and multi-candle formations on the latest completed bar.
    // These are descriptive OHLCV observations, not calibrated probabilities or trade signals.
    if (atr && n >= 2) {
        const Bar& c = b[n - 1];
        const Bar& pv = b[n - 2];
        const double range = c.h - c.l;
        if (range > 0.0) {
            const double body = std::abs(c.c - c.o);
            const double upper = c.h - std::max(c.o, c.c);
            const double lower = std::min(c.o, c.c) - c.l;
            const double br = body / range, ur = upper / range, lr = lower / range;
            const double strength = std::min(1.0, (range / *atr) / 2.0);

            auto context_for = [&](double pattern_low, double pattern_high) {
                bool near_low = false, near_high = false;
                for (const auto& s : a.swings) {
                    if (s.confirm_idx >= n) continue;
                    if (!s.high && std::abs(pattern_low - s.price) <= p.context_atr_distance * *atr) near_low = true;
                    if (s.high && std::abs(pattern_high - s.price) <= p.context_atr_distance * *atr) near_high = true;
                }
                // A pattern spanning both sides of confirmed swing context is ambiguous, never directional.
                return near_low && near_high ? std::string{"AMBIGUOUS"}
                     : near_low ? std::string{"AT_SWING_LOW"}
                     : near_high ? std::string{"AT_SWING_HIGH"}
                     : std::string{"NONE"};
            };
            auto add_for_range = [&](const std::string& name, int bias, bool needs_ctx,
                                     double pattern_low, double pattern_high, double pattern_strength) {
                const std::string ctx = context_for(pattern_low, pattern_high);
                const bool ok = !needs_ctx ||
                    (bias > 0 && ctx == "AT_SWING_LOW") ||
                    (bias < 0 && ctx == "AT_SWING_HIGH");
                a.candles.push_back({name, bias, pattern_strength, ctx, ok});
            };
            auto add = [&](const std::string& name, int bias, bool needs_ctx) {
                add_for_range(name, bias, needs_ctx, c.l, c.h, strength);
            };
            const auto body_low = [](const Bar& x) { return std::min(x.o, x.c); };
            const auto body_high = [](const Bar& x) { return std::max(x.o, x.c); };
            const auto body_ratio = [](const Bar& x) {
                const double r = x.h - x.l;
                return r > 0.0 ? std::abs(x.c - x.o) / r : 0.0;
            };

            // Single-candle catalogue.
            if (br <= 0.1) add("DOJI", 0, false);
            if (br <= 0.3 && lr >= 0.6 && ur <= 0.1) {
                if (trend == "UPTREND") add("HANGING_MAN", -1, true);
                else add("HAMMER", +1, true);
            }
            if (br <= 0.3 && ur >= 0.6 && lr <= 0.1) {
                if (trend == "DOWNTREND") add("INVERTED_HAMMER", +1, true);
                else add("SHOOTING_STAR", -1, true);
            }
            if (br >= 0.9) add(c.c > c.o ? "BULLISH_MARUBOZU" : "BEARISH_MARUBOZU",
                               c.c > c.o ? +1 : -1, true);
            if (c.h < pv.h && c.l > pv.l) add("INSIDE_BAR", 0, false);
            if (c.h > pv.h && c.l < pv.l) add("OUTSIDE_BAR", 0, false);

            // Two-candle formations. Gap tolerances are deliberately small for 24/7 markets.
            const double previous_range = pv.h - pv.l;
            if (previous_range > 0.0) {
                const double previous_body = std::abs(pv.c - pv.o);
                const double current_body_low = body_low(c), current_body_high = body_high(c);
                const bool body_inside_previous =
                    current_body_low >= body_low(pv) && current_body_high <= body_high(pv);
                const double two_low = std::min(pv.l, c.l);
                const double two_high = std::max(pv.h, c.h);
                const double two_strength = std::min(1.0, (previous_body + body) / (2.0 * *atr));

                if (previous_body / previous_range >= 0.55 && br <= 0.3 && body_inside_previous) {
                    if (pv.c < pv.o && c.c > c.o)
                        add_for_range("BULLISH_HARAMI", +1, true, two_low, two_high, two_strength);
                    if (pv.c > pv.o && c.c < c.o)
                        add_for_range("BEARISH_HARAMI", -1, true, two_low, two_high, two_strength);
                }

                const double previous_mid = (pv.o + pv.c) / 2.0;
                const double gap_tolerance = 0.05 * *atr;
                if (pv.c < pv.o && c.c > c.o && br >= 0.3 &&
                    c.o <= pv.c + gap_tolerance && c.c > previous_mid && c.c < pv.o) {
                    add_for_range("BULLISH_PIERCING_LINE", +1, true, two_low, two_high, two_strength);
                }
                if (pv.c > pv.o && c.c < c.o && br >= 0.3 &&
                    c.o >= pv.c - gap_tolerance && c.c < previous_mid && c.c > pv.o) {
                    add_for_range("BEARISH_DARK_CLOUD_COVER", -1, true, two_low, two_high, two_strength);
                }

                const double tweezer_tolerance = 0.1 * *atr;
                if (tweezer_tolerance > 0.0 && body_ratio(pv) >= 0.3 && br >= 0.3 &&
                    pv.c > pv.o && c.c < c.o &&
                    std::abs(pv.h - c.h) <= tweezer_tolerance) {
                    const double s = std::max(0.0, 1.0 - std::abs(pv.h - c.h) / tweezer_tolerance);
                    add_for_range("TWEEZER_TOP", -1, true, two_low, two_high, s);
                }
                if (tweezer_tolerance > 0.0 && body_ratio(pv) >= 0.3 && br >= 0.3 &&
                    pv.c < pv.o && c.c > c.o &&
                    std::abs(pv.l - c.l) <= tweezer_tolerance) {
                    const double s = std::max(0.0, 1.0 - std::abs(pv.l - c.l) / tweezer_tolerance);
                    add_for_range("TWEEZER_BOTTOM", +1, true, two_low, two_high, s);
                }

                // Engulfing remains separate from partial-penetration piercing/dark-cloud patterns.
                if (previous_body > 0.0 && body > previous_body) {
                    if (pv.c < pv.o && c.c > c.o && c.o <= pv.c && c.c >= pv.o)
                        add_for_range("BULLISH_ENGULFING", +1, true, two_low, two_high, two_strength);
                    if (pv.c > pv.o && c.c < c.o && c.o >= pv.c && c.c <= pv.o)
                        add_for_range("BEARISH_ENGULFING", -1, true, two_low, two_high, two_strength);
                }
            }

            // Three-candle formations: no exchange-style overnight gap is assumed.
            if (n >= 3) {
                const Bar& first = b[n - 3];
                const Bar& middle = b[n - 2];
                const double first_range = first.h - first.l;
                const double middle_range = middle.h - middle.l;
                if (first_range > 0.0 && middle_range > 0.0) {
                    const double first_body = std::abs(first.c - first.o);
                    const double middle_body = std::abs(middle.c - middle.o);
                    const double first_br = body_ratio(first);
                    const double middle_br = body_ratio(middle);
                    const double last_br = body_ratio(c);
                    const double three_low = std::min({first.l, middle.l, c.l});
                    const double three_high = std::max({first.h, middle.h, c.h});
                    const double three_strength =
                        std::min(1.0, (first_body + middle_body + body) / (3.0 * *atr));

                    const bool middle_inside_first_range =
                        middle.h <= first.h && middle.l >= first.l;
                    const double first_mid = (first.o + first.c) / 2.0;
                    if (first.c < first.o && first_br >= 0.55 &&
                        middle_br <= 0.3 && middle_inside_first_range &&
                        c.c > c.o && last_br >= 0.55 &&
                        c.c > first_mid && c.c < first.o) {
                        add_for_range("MORNING_STAR", +1, true, three_low, three_high, three_strength);
                    }
                    if (first.c > first.o && first_br >= 0.55 &&
                        middle_br <= 0.3 && middle_inside_first_range &&
                        c.c < c.o && last_br >= 0.55 &&
                        c.c < first_mid && c.c > first.o) {
                        add_for_range("EVENING_STAR", -1, true, three_low, three_high, three_strength);
                    }

                    const double first_upper = (first.h - body_high(first)) / first_range;
                    const double middle_upper = (middle.h - body_high(middle)) / middle_range;
                    const double last_upper = (c.h - body_high(c)) / range;
                    const double first_lower = (body_low(first) - first.l) / first_range;
                    const double middle_lower = (body_low(middle) - middle.l) / middle_range;
                    const double last_lower = (body_low(c) - c.l) / range;
                    const bool three_soldiers =
                        first.c > first.o && middle.c > middle.o && c.c > c.o &&
                        first_br >= 0.55 && middle_br >= 0.55 && last_br >= 0.55 &&
                        middle.c > first.c && c.c > middle.c &&
                        middle.o >= body_low(first) && middle.o <= body_high(first) &&
                        c.o >= body_low(middle) && c.o <= body_high(middle) &&
                        first_upper <= 0.25 && middle_upper <= 0.25 && last_upper <= 0.25;
                    if (three_soldiers)
                        add_for_range("THREE_WHITE_SOLDIERS", +1, true, three_low, three_high, three_strength);

                    const bool three_crows =
                        first.c < first.o && middle.c < middle.o && c.c < c.o &&
                        first_br >= 0.55 && middle_br >= 0.55 && last_br >= 0.55 &&
                        middle.c < first.c && c.c < middle.c &&
                        middle.o >= body_low(first) && middle.o <= body_high(first) &&
                        c.o >= body_low(middle) && c.o <= body_high(middle) &&
                        first_lower <= 0.25 && middle_lower <= 0.25 && last_lower <= 0.25;
                    if (three_crows)
                        add_for_range("THREE_BLACK_CROWS", -1, true, three_low, three_high, three_strength);
                }
            }
        }
    }

    // Descriptive regime (NOT calibrated).
    if (n < 60 || !atr) { a.regime = "UNCERTAIN"; a.regime_reason = "INSUFFICIENT_HISTORY_OR_ATR"; }
    else {
        double path = 0.0;
        for (std::size_t i = n - 20; i < n; ++i) path += std::abs(b[i].c - b[i - 1].c);
        const double net = b[n - 1].c - b[n - 21].c;
        const double er = path > 0.0 ? std::abs(net) / path : 0.0;
        double tr50 = 0.0;
        for (std::size_t i = n - 50; i < n; ++i)
            tr50 += std::max({b[i].h - b[i].l, std::abs(b[i].h - b[i - 1].c), std::abs(b[i].l - b[i - 1].c)});
        tr50 /= 50.0;
        const double ratio = tr50 > 0.0 ? *atr / tr50 : 1.0;
        const int dir = net > 0 ? 1 : (net < 0 ? -1 : 0);
        if (trend == "UPTREND" && dir > 0) { a.regime = er >= 0.35 ? "STRONG_UPTREND" : "WEAK_UPTREND"; a.regime_reason = "STRUCTURE_AND_DRIFT_AGREE"; }
        else if (trend == "DOWNTREND" && dir < 0) { a.regime = er >= 0.35 ? "STRONG_DOWNTREND" : "WEAK_DOWNTREND"; a.regime_reason = "STRUCTURE_AND_DRIFT_AGREE"; }
        else if ((trend == "UPTREND" && dir < 0) || (trend == "DOWNTREND" && dir > 0)) { a.regime = "UNCERTAIN"; a.regime_reason = "STRUCTURE_DRIFT_CONFLICT"; }
        else if (ratio >= 1.5) { a.regime = "VOLATILITY_EXPANSION"; a.regime_reason = "ATR_RATIO_HIGH"; }
        else if (ratio <= 0.7 && er < 0.25) { a.regime = "VOLATILITY_COMPRESSION"; a.regime_reason = "ATR_RATIO_LOW_LOW_EFFICIENCY"; }
        else if (er < 0.25) { a.regime = "RANGE_BOUND"; a.regime_reason = "LOW_EFFICIENCY"; }
        else { a.regime = "TRANSITIONING"; a.regime_reason = "NO_RULE_MATCH"; }
    }

    // Evidence: only structure events (last 10 bars), contextual candles, trending regimes.
    if (a.data_status == "OK") {
        for (const auto& e : a.events)
            if (e.idx + 10 >= n)
                a.evidence.push_back({"market_structure", e.type, e.bullish ? "BULLISH" : "BEARISH",
                                      e.bullish ? "STRUCTURE_DERIVED:U" : "STRUCTURE_DERIVED:D", e.swing_idx, e.idx, 0.0});
        for (const auto& c : a.candles)
            if (c.bias != 0 && c.contextual)  // all candle patterns on one bar share ONE group (correlated)
                a.evidence.push_back({"candlestick", c.name, c.bias > 0 ? "BULLISH" : "BEARISH",
                                      "PRICE_EVENT:" + std::to_string(n - 1) + (c.bias > 0 ? "U" : "D"), n - 1, n - 1, c.strength});
        if (a.regime == "STRONG_UPTREND" || a.regime == "WEAK_UPTREND")
            a.evidence.push_back({"regime", a.regime, "BULLISH", "STRUCTURE_DERIVED:U", n - 1, n - 1, 0.0});  // regime is derived from the same swings
        if (a.regime == "STRONG_DOWNTREND" || a.regime == "WEAK_DOWNTREND")
            a.evidence.push_back({"regime", a.regime, "BEARISH", "STRUCTURE_DERIVED:D", n - 1, n - 1, 0.0});
        a.verdict = fuse_verdict(a.evidence);
    }
    return a;
}

inline nlohmann::json to_json(const Analysis& a, const std::string& symbol, const std::string& timeframe) {
    using J = nlohmann::json;
    J j;
    j["schema"] = "cfss.analytical_core.v1";
    j["engine_version"] = kEngineVersion;
    j["symbol"] = symbol; j["timeframe"] = timeframe;
    j["analysis_timestamp_ms"] = a.as_of_ms; j["latest_bar_open_ms"] = a.latest_bar_ms;
    j["data_status"] = a.data_status; j["data_error"] = a.data_error.empty() ? J(nullptr) : J(a.data_error);
    j["bars_used"] = a.bars_used;
    j["input_fingerprint"] = a.input_fingerprint.empty() ? J(nullptr) : J(a.input_fingerprint);
    j["measurement_class"] = "OHLCV_DERIVED_PROXY";
    j["source_provenance_status"] = "UNAVAILABLE";
    j["market_regime"] = {{"label", a.regime}, {"reason", a.regime_reason}, {"calibration_status", "NOT_CALIBRATED"}};
    j["market_structure_state"] = a.structure_state;
    j["swings"] = J::array();
    for (const auto& s : a.swings)
        j["swings"].push_back({{"type", s.high ? "HIGH" : "LOW"}, {"label", s.label}, {"pivot_idx", s.idx},
                               {"confirmed_at_idx", s.confirm_idx}, {"price", s.price}, {"measurement_class", "OHLCV_DERIVED_PROXY"}});
    j["structural_events"] = J::array();
    for (const auto& e : a.events)
        j["structural_events"].push_back({{"type", e.type}, {"bullish", e.bullish}, {"idx", e.idx},
                                          {"broken_swing_idx", e.swing_idx}, {"level", e.level}, {"status", "CONFIRMED"}, {"measurement_class", "OHLCV_DERIVED_PROXY"}});
    j["candlestick_patterns"] = J::array();
    for (const auto& c : a.candles)
        j["candlestick_patterns"].push_back({{"name", c.name}, {"bias", c.bias}, {"strength", c.strength},
                                             {"context", c.context}, {"contextual", c.contextual}, {"measurement_class", "OHLCV_DERIVED_PROXY"}});
    for (const char* k : {"chart_patterns", "price_action_observations", "liquidity_observations", "multi_timeframe_alignment"})
        j[k] = {{"status", "NOT_IMPLEMENTED"}};
    j["bullish_evidence"] = J::array(); j["bearish_evidence"] = J::array();
    for (const auto& e : a.evidence)
        (e.direction == "BULLISH" ? j["bullish_evidence"] : j["bearish_evidence"]).push_back(
            {{"module", e.module}, {"category", e.category}, {"independent_group", e.group},
             {"detected_idx", e.detect_idx}, {"confirmed_idx", e.confirm_idx}, {"strength", e.strength}});
    const auto gc = independent_group_counts(a.evidence);
    j["independent_group_count"] = {{"bullish", gc.first}, {"bearish", gc.second}};
    j["evidence_verdict"] = a.verdict;
    j["analytical_score"] = nullptr;
    j["calibration_status"] = "NOT_CALIBRATED";
    j["confidence_status"] = "NOT_CALIBRATED";
    j["missing_data"] = a.missing_data;
    j["actionable"] = false;   // the core never emits signals
    j["trade_execution_allowed"] = false;
    return j;
}

} // namespace cfss::analytical
