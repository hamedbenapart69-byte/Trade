#include "cfss/analytical_liquidity.hpp"
#include <iostream>
using namespace cfss::analytical;
static int g_fail = 0, g_total = 0;
#define CHECK(c) do { ++g_total; if (!(c)) { ++g_fail; std::cerr << "FAIL line " << __LINE__ << ": " #c "\n"; } } while (0)
static constexpr std::int64_t H4 = 4LL * 3600 * 1000;
static std::vector<Bar> flat(std::size_t n) {
    std::vector<Bar> b;
    for (std::size_t i = 0; i < n; ++i) { const std::int64_t t = 1577836800000LL + static_cast<std::int64_t>(i) * H4; b.push_back({t, t + H4, 100, 101, 99, 100, 10}); }
    return b;
}
int main() {
    auto b = flat(80);
    // two equal swing highs at 105 (idx 30, 40) confirmed at 33, 43
    std::vector<Swing> sw = {{true, 30, 33, 105.0, "HH"}, {true, 40, 43, 105.05, "HH"}};
    b[30].h = 105; b[40].h = 105.05;
    // POSITIVE: wick above 105.05 closing back below at bar 60
    b[60].h = 106.0; b[60].c = 104.0;
    auto s = liq::detect(b, sw);
    CHECK(s.size() == 1 && s[0].idx == 60 && !s[0].bullish && s[0].stop == 106.0 && s[0].touches == 2);
    // NEGATIVE: break and close above -> consumed, no signal
    auto b2 = b; b2[60].c = 106.5;
    CHECK(liq::detect(b2, sw).empty());
    // NEGATIVE: pool already traded through before -> no later sweep signal
    auto b3 = b; b3[50].h = 107.0; b3[50].c = 106.0;
    CHECK(liq::detect(b3, sw).empty());
    // BOUNDARY: single touch is not a pool
    std::vector<Swing> one = {{true, 40, 43, 105.05, "HH"}};
    CHECK(liq::detect(b, one).empty());
    // BOUNDARY: second high far outside tolerance (ATR ~2 -> tol 0.5) is not part of the pool
    std::vector<Swing> far = {{true, 30, 33, 103.0, "HH"}, {true, 40, 43, 105.05, "HH"}};
    CHECK(liq::detect(b, far).empty());
    // Causality: swing confirmed after t is invisible
    std::vector<Swing> late = {{true, 30, 33, 105.0, "HH"}, {true, 40, 70, 105.05, "HH"}};
    CHECK(liq::detect(b, late).empty());
    // Prefix invariance: truncating bars after the sweep leaves the sweep unchanged; before it removes it
    std::vector<Bar> pre(b.begin(), b.begin() + 61);
    auto sp = liq::detect(pre, sw);
    CHECK(sp.size() == 1 && sp[0].idx == 60);
    std::vector<Bar> early(b.begin(), b.begin() + 60);
    CHECK(liq::detect(early, sw).empty());
    // Mirror: lows
    auto bl = flat(80);
    std::vector<Swing> lo = {{false, 30, 33, 95.0, "LL"}, {false, 40, 43, 94.95, "LL"}};
    bl[30].l = 95; bl[40].l = 94.95; bl[60].l = 94.0; bl[60].c = 96.0;
    auto sl = liq::detect(bl, lo);
    CHECK(sl.size() == 1 && sl[0].bullish && sl[0].stop == 94.0);
    std::cout << (g_total - g_fail) << "/" << g_total << " checks passed\n";
    return g_fail ? 1 : 0;
}
