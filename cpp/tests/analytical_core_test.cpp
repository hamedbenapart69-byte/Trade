#include "cfss/analytical_core.hpp"
#include <fstream>
#include <iostream>
#include <limits>
#include <set>
#include <utility>
using namespace cfss::analytical;
namespace {
int checks = 0, failures = 0;
constexpr std::int64_t H4 = 4LL * 3600 * 1000;
Analysis analyze_h4(const std::vector<Bar>& bars, std::int64_t as_of, Params p = {}) {
    if (p.interval_ms == 0) p.interval_ms = H4;
    return cfss::analytical::analyze(bars, as_of, p);
}
void check(bool ok, const std::string& n) { ++checks; if (!ok) { ++failures; std::cerr << "FAIL: " << n << '\n'; } }
Bar bar(std::size_t i, double o, double h, double l, double c) { return {static_cast<std::int64_t>(i) * H4, static_cast<std::int64_t>(i + 1) * H4, o, h, l, c, 1000.0}; }
std::int64_t end_of(const std::vector<Bar>& b) { return b.back().available_at_ms; }
// Piecewise-linear close path, 5 bars per leg, tiny wicks (deterministic).
std::vector<Bar> legs(const std::vector<double>& targets, double w = 0.1) {
    std::vector<Bar> b; double prev = targets[0]; std::size_t i = 0;
    for (std::size_t k = 1; k < targets.size(); ++k)
        for (int s = 1; s <= 5; ++s) {
            double c = targets[k - 1] + (targets[k] - targets[k - 1]) * s / 5.0;
            b.push_back(bar(i++, prev, std::max(prev, c) + w, std::min(prev, c) - w, c)); prev = c;
        }
    return b;
}
std::vector<Bar> random_walk(std::size_t n, std::uint32_t seed) {
    std::vector<Bar> b; double p = 100.0; std::uint32_t s = seed;
    auto rnd = [&]() { s = s * 1664525u + 1013904223u; return static_cast<double>(s >> 8) / 16777216.0 - 0.5; };
    for (std::size_t i = 0; i < n; ++i) { double c = p + rnd() * 2.0; b.push_back(bar(i, p, std::max(p, c) + std::abs(rnd()), std::min(p, c) - std::abs(rnd()), c)); p = c; }
    return b;
}
}
int main(int argc, char** argv) {
    // 1: non-repainting - prefix analysis equals prefix of full analysis (swings, labels, events)
    auto rw = random_walk(300, 7);
    auto full = analyze_h4(rw, end_of(rw));
    bool stable = true;
    for (std::size_t m = 20; m <= rw.size(); m += 7) {
        auto pa = analyze_h4(rw, rw[m - 1].available_at_ms);
        std::size_t cnt = 0;
        for (const auto& s : full.swings) {
            if (s.confirm_idx >= m) continue;
            if (cnt >= pa.swings.size() || pa.swings[cnt].idx != s.idx || pa.swings[cnt].label != s.label || pa.swings[cnt].high != s.high) { stable = false; break; }
            ++cnt;
        }
        if (cnt != pa.swings.size()) stable = false;
        std::size_t ec = 0;
        for (const auto& e : full.events) if (e.idx < m) { if (ec >= pa.events.size() || pa.events[ec].idx != e.idx || pa.events[ec].type != e.type) stable = false; ++ec; }
        if (ec != pa.events.size()) stable = false;
    }
    check(stable, "prefix stability (no repainting)");
    // 2: a pivot is not visible before its k-bar confirmation
    auto zz = legs({100, 110, 102, 120, 108, 130, 115, 140, 125, 150, 130, 160, 140});
    auto fz = analyze_h4(zz, end_of(zz));
    check(!fz.swings.empty(), "zigzag has swings");
    bool no_early = true;
    for (const auto& s : fz.swings) {
        auto early = analyze_h4(zz, zz[s.confirm_idx - 1].available_at_ms);
        for (const auto& e : early.swings) if (e.idx == s.idx && e.high == s.high) no_early = false;
    }
    check(no_early, "pivot absent one bar before confirmation");
    for (const auto& s : fz.swings) check(s.confirm_idx == s.idx + 3, "confirm_idx = idx + k");
    // 3: labels and trend on zigzag
    int hh = 0, hl = 0;
    for (const auto& s : fz.swings) { if (s.label == "HH") ++hh; if (s.label == "HL") ++hl; }
    check(hh >= 3 && hl >= 3, "HH/HL labelled");
    check(fz.structure_state == "UPTREND", "uptrend state");
    // 4: bullish BOS in uptrend, each level broken once
    std::set<std::size_t> broken; bool dup = false;
    for (const auto& e : fz.events) if (e.bullish) { if (!broken.insert(e.swing_idx).second) dup = true; check(e.type == "BOS", "bos not choch in uptrend"); }
    check(!broken.empty() && !dup, "BOS present, no duplicate breaks");
    // 5: CHoCH on reversal below last higher low
    auto rev = legs({100, 110, 102, 120, 108, 130, 115, 140, 125, 150, 130, 120, 90, 80, 70});
    auto fr = analyze_h4(rev, end_of(rev));
    bool choch = false;
    for (const auto& e : fr.events) if (!e.bullish && e.type == "CHOCH") choch = true;
    check(choch, "bearish CHOCH after uptrend breaks higher low");
    // 6: incomplete candle excluded
    auto early = analyze_h4(zz, zz.back().available_at_ms - 1);
    check(early.bars_used == zz.size() - 1, "incomplete last candle dropped");
    // 7: invalid / duplicate / unordered data
    auto bad = zz; bad[10].h = std::nan(""); check(analyze_h4(bad, end_of(bad)).data_status == "INVALID", "NaN rejected");
    auto dupb = zz; dupb[11].open_ms = dupb[10].open_ms; check(analyze_h4(dupb, end_of(dupb)).data_status == "INVALID", "duplicate rejected");
    auto incons = zz; incons[5].l = incons[5].h + 1.0; check(analyze_h4(incons, end_of(incons)).data_status == "INVALID", "h<l rejected");
    check(analyze_h4({}, 0).data_status == "INSUFFICIENT", "empty insufficient");
    check(cfss::analytical::analyze(zz, end_of(zz)).data_error == "EXPECTED_INTERVAL_REQUIRED",
          "declared timeframe interval is mandatory");
    { std::vector<Bar> every_second; for (std::size_t i = 0; i < zz.size(); i += 2) every_second.push_back(zz[i]);
      Params exact; exact.interval_ms = H4;
      check(analyze_h4(every_second, end_of(every_second), exact).data_error == "GAP_OR_IRREGULAR_SPACING",
            "uniformly missing every second candle is rejected"); }
    { auto huge = bar(0, 100, 101, 99, 100); huge.open_ms = std::numeric_limits<std::int64_t>::max() - H4 + 1;
      huge.available_at_ms = std::numeric_limits<std::int64_t>::max();
      check(analyze_h4({huge}, huge.available_at_ms).data_error == "INVALID_OR_OVERFLOWING_TIMESTAMP",
            "timestamp close-time overflow is rejected");
      auto negative = bar(0, 100, 101, 99, 100); negative.open_ms = -1;
      check(analyze_h4({negative}, negative.available_at_ms).data_error == "INVALID_OR_OVERFLOWING_TIMESTAMP",
            "negative candle timestamps are rejected"); }
    // 8: short history -> insufficient evidence, no direction
    auto sh = random_walk(30, 3); auto fs = analyze_h4(sh, end_of(sh));
    check(fs.data_status == "INSUFFICIENT" && fs.verdict == "INSUFFICIENT_EVIDENCE" && fs.evidence.empty(), "short history no evidence");
    // 9: candle geometry with explicit numbers (V-shape gives a confirmed swing low near 90)
    std::vector<Bar> v = legs({100, 90, 100, 90.4});
    // replace last bar with a hammer: range 1.0, small body at top, long lower wick, low at ~90
    std::size_t n = v.size();
    v[n - 1] = bar(n - 1, 90.9, 91.0, 90.0, 90.95);   // body .05, lower .9, upper .05 of range 1.0
    auto vh = analyze_h4(v, end_of(v));
    bool hammer = false, ctx = false;
    for (const auto& c : vh.candles) if (c.name == "HAMMER") { hammer = true; ctx = c.contextual && c.context == "AT_SWING_LOW"; }
    check(hammer, "hammer geometry");
    check(ctx, "hammer contextual at swing low");
    // same bar far from any swing -> pattern listed but not contextual, no evidence
    std::vector<Bar> mid = legs({100, 110, 120, 130});
    n = mid.size();
    mid[n - 1] = bar(n - 1, 124.9, 125.0, 124.0, 124.95);
    auto mh = analyze_h4(mid, end_of(mid));
    bool listed = false, noctx = true;
    for (const auto& c : mh.candles) if (c.name == "HAMMER") { listed = true; if (c.contextual) noctx = false; }
    check(listed && noctx, "hammer without context is not directional");
    for (const auto& e : mh.evidence) check(e.module != "candlestick", "no candlestick evidence without context");
    // 10: engulfing, doji, marubozu, inside/outside via direct fixtures
    auto base = legs({100, 101, 100, 101, 100, 101});  // 25 bars, ATR ~1
    auto with_last = [&](Bar prev, Bar last) { auto x = base; std::size_t m = x.size(); x[m - 2] = prev; x[m - 1] = last; x[m - 2].open_ms = static_cast<std::int64_t>(m - 2) * H4; x[m - 1].open_ms = static_cast<std::int64_t>(m - 1) * H4; return analyze_h4(x, end_of(x)); };
    auto has = [](const Analysis& a, const std::string& nme) { for (auto& c : a.candles) if (c.name == nme) return true; return false; };
    auto with_last2 = [&](std::vector<Bar> x, Bar prev, Bar last) {
        const std::size_t count = x.size();
        prev.open_ms = static_cast<std::int64_t>(count - 2) * H4;
        prev.available_at_ms = static_cast<std::int64_t>(count - 1) * H4;
        last.open_ms = static_cast<std::int64_t>(count - 1) * H4;
        last.available_at_ms = static_cast<std::int64_t>(count) * H4;
        x[count - 2] = prev; x[count - 1] = last;
        return analyze_h4(x, end_of(x));
    };
    auto with_last3 = [&](std::vector<Bar> x, Bar first, Bar middle, Bar last) {
        const std::size_t count = x.size();
        first.open_ms = static_cast<std::int64_t>(count - 3) * H4;
        first.available_at_ms = static_cast<std::int64_t>(count - 2) * H4;
        middle.open_ms = static_cast<std::int64_t>(count - 2) * H4;
        middle.available_at_ms = static_cast<std::int64_t>(count - 1) * H4;
        last.open_ms = static_cast<std::int64_t>(count - 1) * H4;
        last.available_at_ms = static_cast<std::int64_t>(count) * H4;
        x[count - 3] = first; x[count - 2] = middle; x[count - 1] = last;
        return analyze_h4(x, end_of(x));
    };
    const auto vbase = legs({100, 90, 100, 90.4});
    const auto hbase = legs({100, 110, 100, 109.6});

    // 10a: multi-candle reversal/continuation catalogue, context-gated at confirmed pivots.
    const auto morning_first = bar(0, 92.0, 92.1, 90.5, 90.7);
    const auto morning_middle = bar(0, 90.7, 91.0, 90.6, 90.75);
    const auto morning_last = bar(0, 90.75, 92.0, 90.7, 91.8);
    const auto morning = with_last3(vbase, morning_first, morning_middle, morning_last);
    bool morning_context = false;
    for (const auto& x : morning.candles)
        if (x.name == "MORNING_STAR") morning_context = x.contextual && x.context == "AT_SWING_LOW";
    check(has(morning, "MORNING_STAR") && morning_context, "morning star confirmed at swing low");
    const auto forming_morning = with_last2(vbase, morning_middle, morning_last);
    check(!has(forming_morning, "MORNING_STAR"), "morning star not emitted before third candle");
    const auto weak_morning = with_last3(vbase, morning_first, morning_middle,
                                         bar(0, 90.75, 91.4, 90.7, 91.2));
    check(!has(weak_morning, "MORNING_STAR"), "morning star rejected when close fails midpoint");
    auto invalidated_morning_bars = vbase;
    {
        const std::size_t count = invalidated_morning_bars.size();
        auto f = morning_first, m = morning_middle, l = morning_last;
        f.open_ms = static_cast<std::int64_t>(count - 3) * H4; f.available_at_ms = static_cast<std::int64_t>(count - 2) * H4;
        m.open_ms = static_cast<std::int64_t>(count - 2) * H4; m.available_at_ms = static_cast<std::int64_t>(count - 1) * H4;
        l.open_ms = static_cast<std::int64_t>(count - 1) * H4; l.available_at_ms = static_cast<std::int64_t>(count) * H4;
        invalidated_morning_bars[count - 3] = f; invalidated_morning_bars[count - 2] = m; invalidated_morning_bars[count - 1] = l;
        invalidated_morning_bars.push_back(bar(count, 91.8, 92.0, 89.9, 90.0));
    }
    check(!has(analyze_h4(invalidated_morning_bars, end_of(invalidated_morning_bars)), "MORNING_STAR"),
          "morning-star event is not carried after invalidating close");

    const auto evening = with_last3(hbase,
        bar(0, 108.5, 110.1, 108.4, 110.0),
        bar(0, 109.9, 110.05, 109.7, 109.85),
        bar(0, 109.85, 110.0, 108.1, 108.8));
    bool evening_context = false;
    for (const auto& x : evening.candles)
        if (x.name == "EVENING_STAR") evening_context = x.contextual && x.context == "AT_SWING_HIGH";
    check(has(evening, "EVENING_STAR") && evening_context, "evening star confirmed at swing high");

    const auto bullish_harami = with_last2(vbase,
        bar(0, 92.0, 92.1, 90.5, 90.7),
        bar(0, 91.0, 91.4, 90.9, 91.1));
    check(has(bullish_harami, "BULLISH_HARAMI"), "bullish harami");
    const auto bearish_harami = with_last2(hbase,
        bar(0, 108.5, 110.1, 108.4, 110.0),
        bar(0, 109.7, 109.9, 109.2, 109.6));
    check(has(bearish_harami, "BEARISH_HARAMI"), "bearish harami");
    const auto bad_harami = with_last2(vbase,
        bar(0, 92.0, 92.1, 90.5, 90.7),
        bar(0, 90.6, 92.3, 90.4, 92.2));
    check(!has(bad_harami, "BULLISH_HARAMI"), "harami rejected when body escapes prior body");

    const auto piercing = with_last2(vbase,
        bar(0, 92.0, 92.1, 90.5, 90.7),
        bar(0, 90.7, 91.7, 90.6, 91.5));
    check(has(piercing, "BULLISH_PIERCING_LINE"), "bullish piercing line without overnight gap");
    const auto weak_piercing = with_last2(vbase,
        bar(0, 92.0, 92.1, 90.5, 90.7),
        bar(0, 90.7, 91.4, 90.6, 91.2));
    check(!has(weak_piercing, "BULLISH_PIERCING_LINE"), "piercing line rejected below midpoint");
    const auto dark_cloud = with_last2(hbase,
        bar(0, 108.5, 110.1, 108.4, 110.0),
        bar(0, 110.0, 110.05, 108.8, 109.0));
    check(has(dark_cloud, "BEARISH_DARK_CLOUD_COVER"), "bearish dark cloud cover without overnight gap");

    const auto tweezer_top = with_last2(hbase,
        bar(0, 109.2, 110.10, 109.0, 110.0),
        bar(0, 110.0, 110.12, 108.9, 109.1));
    check(has(tweezer_top, "TWEEZER_TOP"), "tweezer top within ATR tolerance");
    const auto tweezer_bottom = with_last2(vbase,
        bar(0, 92.0, 92.1, 90.50, 90.7),
        bar(0, 90.7, 91.5, 90.52, 91.4));
    check(has(tweezer_bottom, "TWEEZER_BOTTOM"), "tweezer bottom within ATR tolerance");
    const auto bad_tweezer = with_last2(hbase,
        bar(0, 109.2, 110.1, 109.0, 110.0),
        bar(0, 110.0, 111.0, 108.9, 109.1));
    check(!has(bad_tweezer, "TWEEZER_TOP"), "tweezer top rejected outside ATR tolerance");

    const auto soldiers = with_last3(vbase,
        bar(0, 90.3, 91.1, 90.2, 91.0),
        bar(0, 90.8, 91.8, 90.7, 91.6),
        bar(0, 91.4, 92.4, 91.3, 92.2));
    check(has(soldiers, "THREE_WHITE_SOLDIERS"), "three white soldiers");
    const auto crows = with_last3(hbase,
        bar(0, 109.7, 110.0, 108.8, 108.9),
        bar(0, 109.0, 109.1, 108.0, 108.1),
        bar(0, 108.3, 108.4, 107.2, 107.3));
    check(has(crows, "THREE_BLACK_CROWS"), "three black crows");
    const auto broken_soldiers = with_last3(vbase,
        bar(0, 90.3, 91.1, 90.2, 91.0),
        bar(0, 91.0, 91.2, 90.8, 90.9),
        bar(0, 90.9, 92.4, 90.8, 92.2));
    check(!has(broken_soldiers, "THREE_WHITE_SOLDIERS"), "soldiers rejected when middle candle reverses");

    auto pv_dn = bar(0, 100.6, 100.7, 100.0, 100.1), eng = bar(0, 100.0, 101.0, 99.95, 100.9);
    pv_dn.available_at_ms = (static_cast<std::int64_t>(base.size() - 1)) * H4; eng.available_at_ms = static_cast<std::int64_t>(base.size()) * H4;
    check(has(with_last(pv_dn, eng), "BULLISH_ENGULFING"), "bullish engulfing");
    auto dj = bar(0, 100.50, 101.0, 100.0, 100.52); dj.available_at_ms = static_cast<std::int64_t>(base.size()) * H4;
    check(has(with_last(pv_dn, dj), "DOJI"), "doji");
    auto mz = bar(0, 100.0, 101.0, 100.0, 101.0); mz.available_at_ms = static_cast<std::int64_t>(base.size()) * H4;
    check(has(with_last(pv_dn, mz), "BULLISH_MARUBOZU"), "marubozu");
    auto ins = bar(0, 100.3, 100.5, 100.2, 100.4); ins.available_at_ms = static_cast<std::int64_t>(base.size()) * H4;
    check(has(with_last(pv_dn, ins), "INSIDE_BAR"), "inside bar");
    auto out = bar(0, 100.3, 101.5, 99.5, 100.4); out.available_at_ms = static_cast<std::int64_t>(base.size()) * H4;
    check(has(with_last(pv_dn, out), "OUTSIDE_BAR"), "outside bar");
    // 11: correlated candle patterns on one bar form a single evidence group
    auto fe = with_last(pv_dn, eng);
    std::set<std::string> groups; for (auto& e : fe.evidence) if (e.module == "candlestick") groups.insert(e.group);
    check(groups.size() <= 1, "correlated candle evidence deduplicated to one group");
    // 12: determinism + fail-closed flags
    auto j1 = to_json(analyze_h4(rw, end_of(rw)), "BTCUSDT", "4h"), j2 = to_json(analyze_h4(rw, end_of(rw)), "BTCUSDT", "4h");
    check(j1 == j2, "deterministic JSON");
    { Params changed; changed.interval_ms = H4; changed.swing_k = 4;
      const auto different = analyze_h4(rw, end_of(rw), changed);
      check(different.input_fingerprint != analyze_h4(rw, end_of(rw)).input_fingerprint,
            "input fingerprint includes analytical configuration"); }
    check(j1["actionable"] == false && j1["trade_execution_allowed"] == false && j1["calibration_status"] == "NOT_CALIBRATED" &&
          j1["analytical_score"].is_null() && j1["chart_patterns"]["status"] == "NOT_IMPLEMENTED", "output contract flags");
    // 13: non-vacuity of the stability test
    check(full.swings.size() > 20 && full.events.size() > 5, "random-walk fixture is non-trivial");
    // ---- Audit regression tests (PR #205 audit) ----
    // R1: gap in the series fails closed (also when created by dropping a mid bar as unavailable)
    { auto g = zz; g.erase(g.begin() + 20, g.begin() + 25);
      auto a = analyze_h4(g, end_of(g)); check(a.data_status == "INVALID" && a.data_error == "GAP_OR_IRREGULAR_SPACING", "R1 gap rejected");
      auto m = zz; m[30].available_at_ms = m.back().available_at_ms + H4;
      auto b2 = analyze_h4(m, end_of(m)); check(b2.data_status == "INVALID", "R1 mid-bar unavailable -> gap rejected");
      Params pr; pr.interval_ms = 2 * H4; check(analyze_h4(zz, end_of(zz), pr).data_status == "INVALID", "R1 explicit interval mismatch rejected"); }
    // R2: a bar may never be available before its own close (lookahead guard)
    { auto g = zz; g.back().available_at_ms = g.back().open_ms - 1;
      check(analyze_h4(g, g[g.size() - 2].available_at_ms).data_status == "INVALID", "R2 available_at < open rejected");
      auto g2 = zz; g2.back().available_at_ms = g2.back().open_ms + H4 - 1;
      check(analyze_h4(g2, end_of(g2)).data_status == "INVALID", "R2 available before close rejected"); }
    // R3: Infinity, NaN/negative volume, invalid params
    { auto g = zz; g[7].h = INFINITY; check(analyze_h4(g, end_of(g)).data_status == "INVALID", "R3 +Inf rejected");
      g = zz; g[7].l = -INFINITY; check(analyze_h4(g, end_of(g)).data_status == "INVALID", "R3 -Inf rejected");
      g = zz; g[3].v = std::nan(""); check(analyze_h4(g, end_of(g)).data_status == "INVALID", "R3 NaN volume rejected");
      g = zz; g[3].v = -1.0; check(analyze_h4(g, end_of(g)).data_status == "INVALID", "R3 negative volume rejected");
      Params pk; pk.swing_k = 0; check(analyze_h4(zz, end_of(zz), pk).data_error == "INVALID_PARAMS", "R3 k=0 rejected");
      Params pa; pa.atr_period = 0; check(analyze_h4(zz, end_of(zz), pa).data_error == "INVALID_PARAMS", "R3 atr=0 rejected"); }
    // R4: equal highs/lows are neither HH/LH nor HL/LL
    { auto e = legs({100, 110, 102, 110, 102, 110, 100, 105, 100, 104});
      auto a = analyze_h4(e, end_of(e)); int eqh = 0, lh = 0, hh = 0;
      for (const auto& sw : a.swings) if (sw.high) { if (sw.label == "EQH") ++eqh; if (sw.label == "LH") ++lh; if (sw.label == "HH") ++hh; }
      check(eqh >= 1, "R4 equal highs labelled EQH"); (void)lh; (void)hh;
      check(a.structure_state != "UPTREND", "R4 EQH does not create uptrend"); }
    // R5: structure events and the regime derived from the same swings are ONE independent group
    { std::vector<Bar> b; double p = 100; std::uint32_t sd = 1;
      for (std::size_t i = 0; i < 70; ++i) { sd = sd * 1664525u + 1013904223u; double r = static_cast<double>(sd >> 8) / 16777216.0 - 0.5; double c = p + r * 2 + 0.25;
        b.push_back(bar(i, p, std::max(p, c) + 0.3, std::min(p, c) - 0.3, c)); p = c; }
      auto a = analyze_h4(b, end_of(b)); int items = 0; for (const auto& e : a.evidence) if (e.direction == "BULLISH") ++items;
      auto gc = independent_group_counts(a.evidence);
      check(items >= 2, "R5 fixture yields correlated bullish items"); check(gc.first == 1 && gc.second == 0, "R5 correlated items = one group");
      check(to_json(a, "X", "4h")["independent_group_count"]["bullish"] == 1, "R5 json group count"); }
    // R6: fusion unit tests (conflict is surfaced, absence is not a direction, duplicates collapse)
    { std::vector<Evidence> ev;
      check(fuse_verdict(ev) == "INSUFFICIENT_EVIDENCE", "R6 empty -> insufficient");
      ev.push_back({"m", "c", "BULLISH", "G1", 1, 1, 0.0}); ev.push_back({"m", "c2", "BULLISH", "G1", 1, 1, 0.0});
      check(independent_group_counts(ev).first == 1 && fuse_verdict(ev) == "BULLISH_EVIDENCE", "R6 same group counted once");
      ev.push_back({"m", "c3", "BEARISH", "G2", 1, 1, 0.0});
      check(fuse_verdict(ev) == "CONFLICTING_EVIDENCE", "R6 bull+bear -> conflicting, not averaged");
      ev.push_back({"m", "neutral", "NEUTRAL", "G3", 1, 1, 1.0});
      ev.push_back({"m", "unknown", "UNKNOWN", "G4", 1, 1, 1.0});
      check(fuse_verdict(ev) == "CONFLICTING_EVIDENCE", "R6 neutral/unknown evidence cannot add bearish bias");
      std::vector<Evidence> neutral{{"m","n","NEUTRAL","N",1,1,1.0},{"m","u","UNKNOWN","U",1,1,1.0}};
      check(fuse_verdict(neutral) == "INSUFFICIENT_EVIDENCE" &&
            independent_group_counts(neutral) == std::make_pair(std::size_t{0}, std::size_t{0}),
            "neutral and unknown evidence are ignored by directional fusion"); }
    // R7: candle near both a swing low and a swing high is ambiguous, never directional
    { auto t = legs({100, 100.4, 100, 100.4, 100, 100.4, 100, 100.4, 100, 100.4, 100, 100.4, 100, 100.4}, 0.05);
      std::size_t m = t.size(); t[m - 1] = bar(m - 1, 100.38, 100.4, 100.0, 100.39);
      auto a = analyze_h4(t, end_of(t)); bool amb = false, anyctx = false;
      for (const auto& c : a.candles) { if (c.context == "AMBIGUOUS") amb = true; if (c.bias != 0 && c.contextual) anyctx = true; }  // neutral patterns never carry direction
      check(amb && !anyctx, "R7 ambiguous context is not contextual");
      for (const auto& e : a.evidence) check(e.module != "candlestick", "R7 no candle evidence when ambiguous"); }
    // R8: strengthened prefix stability - EVERY prefix, ALL fields of swings and events
    { bool ok = true;
      for (std::size_t m = 20; m <= rw.size(); ++m) {
        auto pa = analyze_h4(rw, rw[m - 1].available_at_ms); std::size_t c1 = 0, c2 = 0;
        for (const auto& x : full.swings) { if (x.confirm_idx >= m) continue;
          if (c1 >= pa.swings.size()) { ok = false; break; }
          const auto& y = pa.swings[c1++]; if (y.idx != x.idx || y.confirm_idx != x.confirm_idx || y.high != x.high || y.price != x.price || y.label != x.label) ok = false; }
        if (c1 != pa.swings.size()) ok = false;
        for (const auto& x : full.events) { if (x.idx >= m) continue;
          if (c2 >= pa.events.size()) { ok = false; break; }
          const auto& y = pa.events[c2++]; if (y.idx != x.idx || y.type != x.type || y.bullish != x.bullish || y.level != x.level || y.swing_idx != x.swing_idx) ok = false; }
        if (c2 != pa.events.size()) ok = false; }
      check(ok, "R8 every prefix: swings+events identical (all fields)"); }
    // R9: future candles cannot alter earlier output even when wildly different (append crash + spike)
    { auto base2 = random_walk(200, 11); auto ext = base2;
      for (std::size_t i = 200; i < 230; ++i) ext.push_back(bar(i, 100, i % 2 ? 500 : 101, i % 2 ? 99 : 1, i % 2 ? 400 : 50));
      auto a0 = analyze_h4(base2, end_of(base2)), a1 = analyze_h4(ext, base2.back().available_at_ms);
      check(to_json(a0, "S", "4h") == to_json(a1, "S", "4h"), "R9 as_of cut makes later candles invisible (byte-identical JSON)"); }
    // R10: optional sample dump for schema validation in CI
    if (argc > 1) { std::ofstream(argv[1]) << to_json(analyze_h4(rw, end_of(rw)), "BTCUSDT", "4h").dump(2) << '\n'; }
    std::cout << "analytical_core_tests checks=" << checks << " failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
