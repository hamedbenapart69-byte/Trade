#include "cfss/analytical_core.hpp"
#include "cfss/analytical_observations.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <iostream>
#include <fstream>
#include <string>
#include <set>
#include <utility>
#include <vector>

using namespace cfss::analytical;
using namespace cfss::analytical::v02;

namespace {
int checks = 0;
int failures = 0;
constexpr std::int64_t H4 = 4LL * 60LL * 60LL * 1000LL;

void check(bool ok, const std::string& name) {
    ++checks;
    if (!ok) { ++failures; std::cerr << "FAIL: " << name << '\n'; }
}

Bar make_bar(std::size_t i, double o, double h, double l, double c) {
    const auto open = static_cast<std::int64_t>(i) * H4;
    return {open, open + H4, o, h, l, c, 1000.0};
}

std::vector<Bar> warmup(std::size_t n = 65) {
    std::vector<Bar> out;
    double p = 50.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double c = 50.0 + 50.0 * static_cast<double>(i + 1) / static_cast<double>(n);
        out.push_back(make_bar(i, p, c + 0.15, p - 0.15, c));
        p = c;
    }
    return out;
}

std::vector<Bar> append_legs(std::vector<Bar> out, const std::vector<double>& targets, double wick = 0.1) {
    double prev = out.back().c;
    for (std::size_t k = 0; k < targets.size(); ++k) {
        const double target = targets[k];
        for (int s = 1; s <= 5; ++s) {
            const double c = prev + (target - prev) * static_cast<double>(s) / 5.0;
            const double o = (s == 1) ? prev : out.back().c;
            const auto idx = out.size();
            out.push_back(make_bar(idx, o, std::max(o, c) + wick, std::min(o, c) - wick, c));
        }
        prev = target;
    }
    return out;
}

std::vector<Bar> append_bar(std::vector<Bar> b, double o, double h, double l, double c) {
    b.push_back(make_bar(b.size(), o, h, l, c));
    return b;
}

bool has_pattern(const Result& r, const std::string& type, const std::string& status = "") {
    return std::any_of(r.chart_patterns.begin(), r.chart_patterns.end(), [&](const Observation& x) {
        return x.type == type && (status.empty() || x.status == status);
    });
}
bool has_pa(const Result& r, const std::string& type) {
    return std::any_of(r.price_action.begin(), r.price_action.end(), [&](const Observation& x) { return x.type == type; });
}
Analysis run_core(const std::vector<Bar>& b, std::int64_t at);
void debug_patterns(const std::string& label, const std::vector<Bar>& bars, const Result& result) {
    const auto core = run_core(bars, bars.back().available_at_ms);
    std::cerr << "DEBUG " << label << " chart_patterns=" << result.chart_patterns.size() << " swings=" << core.swings.size() << '\n';
    for (const auto& s : core.swings)
        std::cerr << "SWING idx=" << s.idx << " high=" << s.high << " price=" << s.price
                  << " confirm=" << s.confirm_idx << '\n';
    for (const auto& p : result.chart_patterns)
        std::cerr << "PATTERN type=" << p.type << " status=" << p.status << " dir=" << p.direction
                  << " start=" << p.start_idx << " formed=" << p.formed_idx
                  << " confirm=" << (p.confirmed_idx ? std::to_string(*p.confirmed_idx) : "none")
                  << " invalid=" << (p.invalidated_idx ? std::to_string(*p.invalidated_idx) : "none") << '\n';
}

cfss::analytical::Params h4_core_params() {
    cfss::analytical::Params p;
    p.interval_ms = H4;
    return p;
}
Analysis run_core(const std::vector<Bar>& b, std::int64_t at) {
    return cfss::analytical::analyze(b, at, h4_core_params());
}
Result run(const std::vector<Bar>& b, std::int64_t as_of = -1) {
    const auto at = as_of < 0 ? b.back().available_at_ms : as_of;
    const auto core = run_core(b, at);
    return cfss::analytical::v02::analyze(b, core, at, cfss::analytical::v02::Params{}, h4_core_params());
}
}

int main(int argc, char** argv) {
    // Double top: two confirmed highs, intervening neckline, then a causal close below it.
    auto dt = append_legs(warmup(), {100, 120, 105, 120.1, 105, 98});
    auto dtr = run(dt);
    check(dtr.data_status == "OK", "double-top fixture valid");
    check(has_pattern(dtr, "DOUBLE_TOP", "CONFIRMED"), "double top confirmed after neckline break");
    bool pattern_fused = false;
    for (const auto& e : dtr.fused_evidence)
        if (e.module == "chart_pattern" && e.category == "DOUBLE_TOP" &&
            e.direction == "BEARISH" && e.group == "STRUCTURE_DERIVED:D") pattern_fused = true;
    check(pattern_fused, "confirmed chart pattern enters shared structure evidence group");
    std::set<std::string> bull_groups, bear_groups;
    for (const auto& e : dtr.fused_evidence)
        (e.direction == "BULLISH" ? bull_groups : bear_groups).insert(e.group);
    check(cfss::analytical::independent_group_counts(dtr.fused_evidence) ==
          std::make_pair(bull_groups.size(), bear_groups.size()), "fused group counts match unique groups");
    check(dtr.evidence_verdict == cfss::analytical::fuse_verdict(dtr.fused_evidence),
          "fused verdict uses independent groups only");

    auto forming_top = append_legs(warmup(), {100, 120, 105, 120.1, 110});
    const auto forming_result = run(forming_top);
    check(has_pattern(forming_result, "DOUBLE_TOP", "FORMING"), "unbroken double top remains forming");
    bool forming_promoted = false;
    for (const auto& e : forming_result.fused_evidence)
        if (e.module == "chart_pattern" && e.category == "DOUBLE_TOP") forming_promoted = true;
    check(!forming_promoted, "unconfirmed pattern cannot enter evidence fusion");

    // A close beyond invalidation must win over a later neckline break.
    auto invalidated_top = append_legs(warmup(), {100, 120, 105, 120.1, 110});
    invalidated_top = append_bar(std::move(invalidated_top), 110.0, 122.0, 109.0, 121.0);
    invalidated_top = append_bar(std::move(invalidated_top), 121.0, 122.0, 97.0, 98.0);
    const auto invalidated_top_result = run(invalidated_top);
    const auto invalidated_top_it = std::find_if(
        invalidated_top_result.chart_patterns.begin(), invalidated_top_result.chart_patterns.end(),
        [](const Observation& x) { return x.type == "DOUBLE_TOP"; });
    check(invalidated_top_it != invalidated_top_result.chart_patterns.end() &&
          invalidated_top_it->status == "INVALIDATED" && !invalidated_top_it->confirmed_idx &&
          invalidated_top_it->invalidated_idx.has_value(),
          "double top invalidated before neckline break cannot be confirmed");
    bool invalidated_top_fused = false;
    for (const auto& e : invalidated_top_result.fused_evidence)
        if (e.module == "chart_pattern" && e.category == "DOUBLE_TOP") invalidated_top_fused = true;
    check(!invalidated_top_fused, "invalidated double top is excluded from evidence fusion");

    auto invalidated_bottom = append_legs(warmup(), {100, 80, 95, 80.1, 90});
    invalidated_bottom = append_bar(std::move(invalidated_bottom), 90.0, 91.0, 78.0, 79.0);
    invalidated_bottom = append_bar(std::move(invalidated_bottom), 79.0, 103.0, 78.0, 102.0);
    check(has_pattern(run(invalidated_bottom), "DOUBLE_BOTTOM", "INVALIDATED"),
          "double bottom invalidation preempts later neckline break");

    auto confirmed_then_invalidated = dt;
    confirmed_then_invalidated = append_bar(std::move(confirmed_then_invalidated), 98.0, 123.0, 97.0, 122.0);
    const auto confirmed_then_invalidated_result = run(confirmed_then_invalidated);
    const auto confirmed_then_invalidated_it = std::find_if(
        confirmed_then_invalidated_result.chart_patterns.begin(), confirmed_then_invalidated_result.chart_patterns.end(),
        [](const Observation& x) { return x.type == "DOUBLE_TOP"; });
    check(confirmed_then_invalidated_it != confirmed_then_invalidated_result.chart_patterns.end() &&
          confirmed_then_invalidated_it->status == "INVALIDATED" &&
          confirmed_then_invalidated_it->confirmed_idx.has_value() &&
          confirmed_then_invalidated_it->invalidated_idx.has_value(),
          "confirmed double top records subsequent invalidation");

    auto long_series = warmup();
    for (int cycle = 0; cycle < 10; ++cycle)
        long_series = append_legs(std::move(long_series), {100, 120, 105, 120.1, 105, 98});
    const auto long_result = run(long_series);
    const std::size_t recent_floor = long_series.size() > 120 ? long_series.size() - 120 : 0;
    bool recent_only = true;
    for (const auto& x : long_result.chart_patterns) recent_only = recent_only && x.formed_idx >= recent_floor;
    for (const auto& x : long_result.price_action)
        recent_only = recent_only && x.confirmed_idx && *x.confirmed_idx >= recent_floor;
    check(recent_only, "historical output is bounded to the recent lookback window");

    auto db = append_legs(warmup(), {100, 80, 95, 80.1, 95, 102});
    check(has_pattern(run(db), "DOUBLE_BOTTOM", "CONFIRMED"), "double bottom confirmed after neckline break");

    // Head-and-shoulders: right shoulder is confirmed before the neckline break.
    auto hs = append_legs(warmup(), {100, 120, 105, 130, 104.5, 119.5, 100, 90});
    auto hsr = run(hs);
    check(hsr.data_status == "OK", "head-and-shoulders fixture valid");
    check(has_pattern(hsr, "HEAD_AND_SHOULDERS", "CONFIRMED"), "head-and-shoulders confirmed");
    auto ihs = append_legs(warmup(), {100, 80, 95, 70, 95.5, 80.5, 100, 110});
    check(has_pattern(run(ihs), "INVERSE_HEAD_AND_SHOULDERS", "CONFIRMED"), "inverse head-and-shoulders confirmed");

    auto hs_invalidated = append_legs(warmup(), {100, 120, 105, 130, 104.5, 119.5, 110});
    hs_invalidated = append_bar(std::move(hs_invalidated), 119.5, 132.0, 119.0, 131.0);
    hs_invalidated = append_bar(std::move(hs_invalidated), 131.0, 132.0, 89.0, 90.0);
    check(has_pattern(run(hs_invalidated), "HEAD_AND_SHOULDERS", "INVALIDATED"),
          "head-and-shoulders invalidation preempts later neckline break");

    auto ihs_invalidated = append_legs(warmup(), {100, 80, 95, 70, 95.5, 80.5, 90});
    ihs_invalidated = append_bar(std::move(ihs_invalidated), 80.5, 81.0, 68.0, 69.0);
    ihs_invalidated = append_bar(std::move(ihs_invalidated), 69.0, 111.0, 68.0, 110.0);
    check(has_pattern(run(ihs_invalidated), "INVERSE_HEAD_AND_SHOULDERS", "INVALIDATED"),
          "inverse head-and-shoulders invalidation preempts later neckline break");

    // Symmetrical triangle: three descending highs and three rising lows, then an upside break.
    auto tri = append_legs(warmup(), {100, 120, 100, 115, 102, 112, 104, 109, 106, 118});
    auto trir = run(tri);
    check(trir.data_status == "OK", "triangle fixture valid");
    check(has_pattern(trir, "SYMMETRICAL_TRIANGLE", "CONFIRMED"), "symmetrical triangle breakout");

    check(!has_pattern(trir, "BULLISH_PENNANT") && !has_pattern(trir, "BEARISH_PENNANT"),
          "deep retracement triangle is not mislabeled as a pennant");

    // Bull flag: strong pole, parallel downward consolidation, then breakout.
    auto bull_flag_forming = append_legs(warmup(), {95, 130, 124, 128, 122, 126, 120, 124, 118, 120});
    const auto bull_flag_forming_result = run(bull_flag_forming);
    check(has_pattern(bull_flag_forming_result, "BULLISH_FLAG", "FORMING"),
          "bull flag remains forming before breakout");
    bool forming_flag_has_no_direction = false;
    for (const auto& x : bull_flag_forming_result.chart_patterns)
        if (x.type == "BULLISH_FLAG" && x.status == "FORMING")
            forming_flag_has_no_direction = x.direction == "NONE" && !x.confirmed_idx;
    check(forming_flag_has_no_direction, "forming bull flag has no directional confirmation");
    auto bull_flag_breakout = append_legs(bull_flag_forming, {140});
    const auto bull_flag_result = run(bull_flag_breakout);
    check(has_pattern(bull_flag_result, "BULLISH_FLAG", "CONFIRMED"),
          "bull flag confirms on upside close beyond channel");
    auto bull_flag_invalid = append_legs(bull_flag_forming, {110});
    const auto bull_flag_invalid_result = run(bull_flag_invalid);
    if (!has_pattern(bull_flag_invalid_result, "BULLISH_FLAG", "INVALIDATED"))
        debug_patterns("bull_flag_invalid", bull_flag_invalid, bull_flag_invalid_result);
    check(has_pattern(bull_flag_invalid_result, "BULLISH_FLAG", "INVALIDATED"),
          "bull flag invalidates on close below lower channel");

    // Bear flag: strong down pole followed by a parallel upward retracement channel.
    auto bear_flag_forming = append_legs(warmup(), {130, 95, 101, 97, 103, 99, 105, 101, 107, 103, 105});
    const auto bear_flag_forming_result = run(bear_flag_forming);
    if (!has_pattern(bear_flag_forming_result, "BEARISH_FLAG", "FORMING"))
        debug_patterns("bear_flag_forming", bear_flag_forming, bear_flag_forming_result);
    check(has_pattern(bear_flag_forming_result, "BEARISH_FLAG", "FORMING"),
          "bear flag remains forming before breakdown");
    auto bear_flag_breakout = append_legs(bear_flag_forming, {80});
    const auto bear_flag_breakout_result = run(bear_flag_breakout);
    if (!has_pattern(bear_flag_breakout_result, "BEARISH_FLAG", "CONFIRMED"))
        debug_patterns("bear_flag_breakout", bear_flag_breakout, bear_flag_breakout_result);
    check(has_pattern(bear_flag_breakout_result, "BEARISH_FLAG", "CONFIRMED"),
          "bear flag confirms on downside close beyond channel");
    auto bear_flag_invalid = append_legs(bear_flag_forming, {115});
    const auto bear_flag_invalid_result = run(bear_flag_invalid);
    if (!has_pattern(bear_flag_invalid_result, "BEARISH_FLAG", "INVALIDATED"))
        debug_patterns("bear_flag_invalid", bear_flag_invalid, bear_flag_invalid_result);
    check(has_pattern(bear_flag_invalid_result, "BEARISH_FLAG", "INVALIDATED"),
          "bear flag invalidates on close above upper channel");

    // Pennants require a qualifying pole plus converging boundaries and <=50% retracement.
    auto bull_pennant_forming = append_legs(warmup(), {95, 130, 120, 128, 121, 126.5, 122, 125, 122.5, 123.0});
    check(has_pattern(run(bull_pennant_forming), "BULLISH_PENNANT", "FORMING"),
          "bull pennant remains forming before breakout");
    auto bull_pennant_breakout = append_legs(bull_pennant_forming, {140});
    check(has_pattern(run(bull_pennant_breakout), "BULLISH_PENNANT", "CONFIRMED"),
          "bull pennant confirms on upside close beyond convergence");
    auto bull_pennant_invalid = append_legs(bull_pennant_forming, {110});
    check(has_pattern(run(bull_pennant_invalid), "BULLISH_PENNANT", "INVALIDATED"),
          "bull pennant invalidates on downside break");

    auto bear_pennant_forming = append_legs(warmup(), {130, 95, 103, 99, 102.7, 99.5, 102.4, 100, 100.2});
    check(has_pattern(run(bear_pennant_forming), "BEARISH_PENNANT", "FORMING"),
          "bear pennant remains forming before breakdown");
    auto bear_pennant_breakout = append_legs(bear_pennant_forming, {80});
    check(has_pattern(run(bear_pennant_breakout), "BEARISH_PENNANT", "CONFIRMED"),
          "bear pennant confirms on downside close beyond convergence");
    auto bear_pennant_invalid = append_legs(bear_pennant_forming, {115});
    check(has_pattern(run(bear_pennant_invalid), "BEARISH_PENNANT", "INVALIDATED"),
          "bear pennant invalidates on upside break");

    // Same as-of output must not see the future breakout appended later.
    const auto bull_flag_asof = bull_flag_forming.back().available_at_ms;
    const auto bull_flag_prefix = run(bull_flag_forming);
    const auto bull_flag_future_asof = run(bull_flag_breakout, bull_flag_asof);
    check(cfss::analytical::v02::to_json(bull_flag_prefix, run_core(bull_flag_forming, bull_flag_asof), "BTCUSDT", "4h") ==
          cfss::analytical::v02::to_json(bull_flag_future_asof, run_core(bull_flag_breakout, bull_flag_asof), "BTCUSDT", "4h"),
          "flag output is stable at an earlier as-of when future breakout bars are appended");

    bool flag_causal = true;
    for (const auto& x : bull_flag_result.chart_patterns)
        if (x.type == "BULLISH_FLAG" && x.confirmed_idx)
            flag_causal = flag_causal && *x.confirmed_idx >= x.formed_idx &&
                          *x.confirmed_idx < bull_flag_result.bars_used;
    check(flag_causal, "flag confirmation timestamp is causal");

    bool flag_proxy = false;
    for (const auto& x : bull_flag_result.chart_patterns)
        if (x.type == "BULLISH_FLAG")
            flag_proxy = x.measurement_class == "OHLCV_DERIVED_PROXY";
    check(flag_proxy, "flag is explicitly labelled as OHLCV-derived proxy");
    check(!has_pattern(run(bull_pennant_breakout), "SYMMETRICAL_TRIANGLE"),
          "pennant is not double-counted as a generic symmetrical triangle");

    auto ascending = append_legs(warmup(), {100, 120, 100, 120.1, 105, 120, 110, 125});
    check(has_pattern(run(ascending), "ASCENDING_TRIANGLE", "CONFIRMED"), "ascending triangle breakout");
    auto descending = append_legs(warmup(), {100, 120, 100, 115, 100.1, 110, 100, 105});
    descending = append_bar(std::move(descending), 105.0, 105.5, 88.0, 90.0);
    check(has_pattern(run(descending), "DESCENDING_TRIANGLE", "CONFIRMED"), "descending triangle breakout");

    auto rising_wedge = append_legs(warmup(), {100, 110, 100, 115, 106, 120, 113, 118});
    rising_wedge = append_bar(std::move(rising_wedge), 118.0, 118.5, 108.0, 109.0);
    const auto rising_result = run(rising_wedge);
    check(has_pattern(rising_result, "RISING_WEDGE", "CONFIRMED"), "rising wedge downside break");
    const auto rising_it = std::find_if(rising_result.chart_patterns.begin(), rising_result.chart_patterns.end(),
        [](const Observation& x) { return x.type == "RISING_WEDGE"; });
    check(rising_it != rising_result.chart_patterns.end() &&
          rising_it->invalidation_level > rising_it->reference_level,
          "bearish wedge invalidation is above the broken lower boundary");
    auto falling_wedge = append_legs(warmup(), {100, 120, 110, 115, 106, 110, 102, 105});
    falling_wedge = append_bar(std::move(falling_wedge), 105.0, 122.0, 104.5, 121.0);
    const auto falling_result = run(falling_wedge);
    check(has_pattern(falling_result, "FALLING_WEDGE", "CONFIRMED"), "falling wedge upside break");
    const auto falling_it = std::find_if(falling_result.chart_patterns.begin(), falling_result.chart_patterns.end(),
        [](const Observation& x) { return x.type == "FALLING_WEDGE"; });
    check(falling_it != falling_result.chart_patterns.end() &&
          falling_it->invalidation_level < falling_it->reference_level,
          "bullish wedge invalidation is below the broken upper boundary");

    // Sweep/reclaim: the high trades through a previously confirmed swing, then closes back below.
    auto sweep = append_legs(warmup(), {100, 120, 105});
    sweep = append_bar(std::move(sweep), 105.0, 121.0, 104.0, 119.0);
    auto swr = run(sweep);
    check(swr.data_status == "OK", "sweep fixture valid");
    check(has_pa(swr, "SWEEP_RECLAIM_HIGH"), "high sweep and reclaim observed");
    auto sweep_low = append_legs(warmup(), {100, 80, 95});
    sweep_low = append_bar(std::move(sweep_low), 95.0, 96.0, 79.0, 82.0);
    check(has_pa(run(sweep_low), "SWEEP_RECLAIM_LOW"), "low sweep and reclaim observed");

    // Breakout followed by a retest which holds above the broken level.
    auto retest = append_legs(warmup(), {100, 120, 105});
    retest = append_bar(std::move(retest), 105.0, 122.0, 105.0, 121.0);
    retest = append_bar(std::move(retest), 121.0, 122.0, 119.8, 121.2);
    retest = append_bar(std::move(retest), 121.2, 123.0, 121.0, 122.5);
    auto rtr = run(retest);
    check(has_pa(rtr, "BREAKOUT_UP"), "upward breakout detected");
    check(has_pa(rtr, "BREAKOUT_RETEST_HOLD"), "breakout retest hold detected");
    check(has_pa(rtr, "ACCEPTANCE_ABOVE_LEVEL"), "two-close acceptance detected");

    // A close back through the level is a failed breakout, not a successful continuation.
    auto failed = append_legs(warmup(), {100, 120, 105});
    failed = append_bar(std::move(failed), 105.0, 122.0, 105.0, 121.0);
    failed = append_bar(std::move(failed), 121.0, 122.0, 118.0, 119.0);
    auto fbr = run(failed);
    check(has_pa(fbr, "FAILED_BREAKOUT"), "failed breakout detected");

    // Causality: observations at an earlier as-of must be byte-identical with future bars appended.
    const std::size_t prefix_n = retest.size() - 2;
    const auto prefix_asof = retest[prefix_n - 1].available_at_ms;
    std::vector<Bar> prefix(retest.begin(), retest.begin() + static_cast<std::ptrdiff_t>(prefix_n));
    const auto prefix_core = run_core(prefix, prefix_asof);
    const auto prefix_result = cfss::analytical::v02::analyze(prefix, prefix_core, prefix_asof, cfss::analytical::v02::Params{}, h4_core_params());
    const auto full_core = run_core(retest, prefix_asof);
    const auto full_result = cfss::analytical::v02::analyze(retest, full_core, prefix_asof, cfss::analytical::v02::Params{}, h4_core_params());
    check(cfss::analytical::v02::to_json(prefix_result, prefix_core, "BTCUSDT", "4h") ==
          cfss::analytical::v02::to_json(full_result, full_core, "BTCUSDT", "4h"), "prefix output stable at identical as-of");

    // A same-length altered input cannot be paired with a stale core result.
    auto altered = retest;
    altered[10].c += 0.01;
    const auto stale_core = run_core(retest, retest.back().available_at_ms);
    const auto mismatch = cfss::analytical::v02::analyze(altered, stale_core, retest.back().available_at_ms, cfss::analytical::v02::Params{}, h4_core_params());
    check(mismatch.data_status == "INVALID" && mismatch.data_error == "CORE_INPUT_MISMATCH",
          "same-size modified input rejected");

    // Invalid parameters and incomplete core are fail-closed.
    cfss::analytical::v02::Params bad;
    bad.equal_level_tolerance_atr = 0.0;
    const auto bad_core = run_core(retest, retest.back().available_at_ms);
    check(cfss::analytical::v02::analyze(retest, bad_core, retest.back().available_at_ms, bad, h4_core_params()).data_status == "INVALID",
          "invalid observation parameters rejected");
    auto short_bars = warmup(30);
    const auto short_core = run_core(short_bars, short_bars.back().available_at_ms);
    const auto short_result = cfss::analytical::v02::analyze(short_bars, short_core, short_bars.back().available_at_ms, cfss::analytical::v02::Params{}, h4_core_params());
    check(short_result.data_status == "INSUFFICIENT", "short history remains insufficient");

    // Output is permanently non-actionable and explicitly proxy-derived.
    const auto summary_core = run_core(dt, dt.back().available_at_ms);
    const auto j = cfss::analytical::v02::to_json(dtr, summary_core, "BTCUSDT", "4h");
    check(j["actionable"] == false && j["trade_execution_allowed"] == false &&
          j["calibration_status"] == "NOT_CALIBRATED" && j["analytical_score"].is_null(),
          "observations cannot authorize signals");
    bool proxy = true;
    for (const auto& x : dtr.chart_patterns) proxy = proxy && x.measurement_class == "OHLCV_DERIVED_PROXY";
    for (const auto& x : dtr.price_action) proxy = proxy && x.measurement_class == "OHLCV_DERIVED_PROXY";
    check(proxy, "all derived observations labelled OHLCV proxy");
    bool causal = true;
    for (const auto& x : dtr.chart_patterns) {
        if (x.confirmed_idx) {
            causal = causal && *x.confirmed_idx >= x.formed_idx && *x.confirmed_idx < dtr.bars_used;
            if (x.invalidated_idx)
                causal = causal && *x.invalidated_idx > *x.confirmed_idx && *x.invalidated_idx < dtr.bars_used;
        } else if (x.invalidated_idx) {
            causal = causal && *x.invalidated_idx >= x.formed_idx && *x.invalidated_idx < dtr.bars_used;
        } else causal = causal && x.status == "FORMING" && x.direction == "NONE";
    }
    for (const auto& x : dtr.price_action)
        causal = causal && x.confirmed_idx && *x.confirmed_idx < dtr.bars_used;
    check(causal, "all observations are causally timestamped");
    check(j["core_summary"]["schema"] == "cfss.analytical_core_summary.v1",
          "observations output includes versioned core summary");
    check(j["core_summary"].contains("market_structure_state") &&
          j["core_summary"].contains("candlestick_patterns") &&
          j["core_summary"].contains("market_regime"),
          "core summary exposes structure, candle patterns and regime");
    check(j["core_summary"]["measurement_class"] == "OHLCV_DERIVED_PROXY" &&
          j["core_summary"]["source_provenance_status"] == "UNAVAILABLE",
          "core summary labels OHLCV-derived features as proxy and does not invent provider provenance");
    check(j["core_summary"]["swings"].size() <= 20 &&
          j["core_summary"]["structural_events"].size() <= 10,
          "core summary bounds history for compact delivery");
    auto changed_params = cfss::analytical::v02::Params{};
    changed_params.retest_window_bars += 1;
    const auto changed_observations = cfss::analytical::v02::analyze(
        dt, run_core(dt, dt.back().available_at_ms), dt.back().available_at_ms,
        changed_params, h4_core_params());
    check(changed_observations.input_fingerprint != dtr.input_fingerprint,
          "observation fingerprint includes observation-layer parameters");

    if (argc > 1) {
        const auto bull_flag_core = run_core(bull_flag_breakout, bull_flag_breakout.back().available_at_ms);
        const auto flag_sample_json = cfss::analytical::v02::to_json(
            bull_flag_result, bull_flag_core, "BTCUSDT", "4h");
        std::ofstream sample(argv[1]);
        sample << flag_sample_json.dump(2) << '\n';
        if (!sample) { std::cerr << "sample write failed\n"; return 2; }
    }

    std::cout << "analytical_observations_tests checks=" << checks << " failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
