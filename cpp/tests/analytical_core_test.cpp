#include "cfss/analytical_core.hpp"
#include <iostream>
using namespace cfss::analytical;
namespace {
int checks = 0, failures = 0;
void check(bool ok, const std::string& n) { ++checks; if (!ok) { ++failures; std::cerr << "FAIL: " << n << '\n'; } }
constexpr std::int64_t H4 = 4LL * 3600 * 1000;
Bar bar(std::size_t i, double o, double h, double l, double c) { return {static_cast<std::int64_t>(i) * H4, static_cast<std::int64_t>(i + 1) * H4, o, h, l, c, 1000.0}; }
std::int64_t end_of(const std::vector<Bar>& b) { return b.back().available_at_ms; }
// Piecewise-linear close path, 5 bars per leg, tiny wicks (deterministic).
std::vector<Bar> legs(const std::vector<double>& targets) {
    std::vector<Bar> b; double prev = targets[0]; std::size_t i = 0;
    for (std::size_t k = 1; k < targets.size(); ++k)
        for (int s = 1; s <= 5; ++s) {
            double c = targets[k - 1] + (targets[k] - targets[k - 1]) * s / 5.0;
            b.push_back(bar(i++, prev, std::max(prev, c) + 0.1, std::min(prev, c) - 0.1, c)); prev = c;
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
int main() {
    // 1: non-repainting - prefix analysis equals prefix of full analysis (swings, labels, events)
    auto rw = random_walk(300, 7);
    auto full = analyze(rw, end_of(rw));
    bool stable = true;
    for (std::size_t m = 20; m <= rw.size(); m += 7) {
        auto pa = analyze(rw, rw[m - 1].available_at_ms);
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
    auto fz = analyze(zz, end_of(zz));
    check(!fz.swings.empty(), "zigzag has swings");
    bool no_early = true;
    for (const auto& s : fz.swings) {
        auto early = analyze(zz, zz[s.confirm_idx - 1].available_at_ms);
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
    auto fr = analyze(rev, end_of(rev));
    bool choch = false;
    for (const auto& e : fr.events) if (!e.bullish && e.type == "CHOCH") choch = true;
    check(choch, "bearish CHOCH after uptrend breaks higher low");
    // 6: incomplete candle excluded
    auto early = analyze(zz, zz.back().available_at_ms - 1);
    check(early.bars_used == zz.size() - 1, "incomplete last candle dropped");
    // 7: invalid / duplicate / unordered data
    auto bad = zz; bad[10].h = std::nan(""); check(analyze(bad, end_of(bad)).data_status == "INVALID", "NaN rejected");
    auto dupb = zz; dupb[11].open_ms = dupb[10].open_ms; check(analyze(dupb, end_of(dupb)).data_status == "INVALID", "duplicate rejected");
    auto incons = zz; incons[5].l = incons[5].h + 1.0; check(analyze(incons, end_of(incons)).data_status == "INVALID", "h<l rejected");
    check(analyze({}, 0).data_status == "INSUFFICIENT", "empty insufficient");
    // 8: short history -> insufficient evidence, no direction
    auto sh = random_walk(30, 3); auto fs = analyze(sh, end_of(sh));
    check(fs.data_status == "INSUFFICIENT" && fs.verdict == "INSUFFICIENT_EVIDENCE" && fs.evidence.empty(), "short history no evidence");
    // 9: candle geometry with explicit numbers (V-shape gives a confirmed swing low near 90)
    std::vector<Bar> v = legs({100, 90, 100, 90.4});
    // replace last bar with a hammer: range 1.0, small body at top, long lower wick, low at ~90
    std::size_t n = v.size();
    v[n - 1] = bar(n - 1, 90.9, 91.0, 90.0, 90.95);   // body .05, lower .9, upper .05 of range 1.0
    auto vh = analyze(v, end_of(v));
    bool hammer = false, ctx = false;
    for (const auto& c : vh.candles) if (c.name == "HAMMER") { hammer = true; ctx = c.contextual && c.context == "AT_SWING_LOW"; }
    check(hammer, "hammer geometry");
    check(ctx, "hammer contextual at swing low");
    // same bar far from any swing -> pattern listed but not contextual, no evidence
    std::vector<Bar> mid = legs({100, 110, 120, 130});
    n = mid.size();
    mid[n - 1] = bar(n - 1, 124.9, 125.0, 124.0, 124.95);
    auto mh = analyze(mid, end_of(mid));
    bool listed = false, noctx = true;
    for (const auto& c : mh.candles) if (c.name == "HAMMER") { listed = true; if (c.contextual) noctx = false; }
    check(listed && noctx, "hammer without context is not directional");
    for (const auto& e : mh.evidence) check(e.module != "candlestick", "no candlestick evidence without context");
    // 10: engulfing, doji, marubozu, inside/outside via direct fixtures
    auto base = legs({100, 101, 100, 101, 100, 101});  // 25 bars, ATR ~1
    auto with_last = [&](Bar prev, Bar last) { auto x = base; std::size_t m = x.size(); x[m - 2] = prev; x[m - 1] = last; x[m - 2].open_ms = static_cast<std::int64_t>(m - 2) * H4; x[m - 1].open_ms = static_cast<std::int64_t>(m - 1) * H4; return analyze(x, end_of(x)); };
    auto has = [](const Analysis& a, const std::string& nme) { for (auto& c : a.candles) if (c.name == nme) return true; return false; };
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
    auto j1 = to_json(analyze(rw, end_of(rw)), "BTCUSDT", "4h"), j2 = to_json(analyze(rw, end_of(rw)), "BTCUSDT", "4h");
    check(j1 == j2, "deterministic JSON");
    check(j1["actionable"] == false && j1["trade_execution_allowed"] == false && j1["calibration_status"] == "NOT_CALIBRATED" &&
          j1["analytical_score"].is_null() && j1["chart_patterns"]["status"] == "NOT_IMPLEMENTED", "output contract flags");
    // 13: non-vacuity of the stability test
    check(full.swings.size() > 20 && full.events.size() > 5, "random-walk fixture is non-trivial");
    std::cout << "analytical_core_tests checks=" << checks << " failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
