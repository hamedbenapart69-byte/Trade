#include "cfss/analytical_context.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <random>

using namespace cfss::analytical;
static int g_fail = 0, g_total = 0;
#define CHECK(c) do { ++g_total; if (!(c)) { ++g_fail; std::cerr << "FAIL line " << __LINE__ << ": " #c "\n"; } } while (0)

static constexpr std::int64_t H4 = 4LL * 3600 * 1000;
static std::vector<Bar> walk(std::size_t n, unsigned seed, std::vector<double>* taker, std::vector<double>* fund) {
    std::mt19937_64 g(seed);
    std::normal_distribution<double> nd(0, 0.01);
    std::uniform_real_distribution<double> ud(0.3, 0.7);
    std::vector<Bar> b;
    double c = 100;
    for (std::size_t i = 0; i < n; ++i) {
        const double o = c;
        c = o * std::exp(nd(g));
        const double hi = std::max(o, c) * (1 + std::abs(nd(g)) * 0.5), lo = std::min(o, c) * (1 - std::abs(nd(g)) * 0.5);
        const double v = 1000 * (1 + 0.5 * ud(g));
        const std::int64_t t0 = 1577836800000LL + static_cast<std::int64_t>(i) * H4;
        b.push_back({t0, t0 + H4, o, hi, lo, c, v});
        if (taker) taker->push_back(v * ud(g));
        if (fund) fund->push_back(i % 2 == 0 ? 0.0001 * nd(g) * 100 : 0.0);
    }
    return b;
}
static bool same(const ctx::Features& a, const ctx::Features& b) {
    return a.atr14 == b.atr14 && a.atr_pct == b.atr_pct && a.er20 == b.er20 && a.relvol == b.relvol && a.taker == b.taker &&
           a.taker_z == b.taker_z && a.fund_z == b.fund_z && a.dtrend == b.dtrend && a.dtrend_valid == b.dtrend_valid;
}

int main() {
    std::vector<double> tk, fd;
    const auto b = walk(1500, 7, &tk, &fd);
    const auto full = ctx::compute(b, tk, fd);
    // 1. Prefix invariance (non-repainting): features at i computed on any prefix equal those on the full series
    for (std::size_t cut : {400u, 777u, 1203u, 1499u}) {
        std::vector<Bar> pb(b.begin(), b.begin() + static_cast<std::ptrdiff_t>(cut));
        std::vector<double> pt(tk.begin(), tk.begin() + static_cast<std::ptrdiff_t>(cut)), pf(fd.begin(), fd.begin() + static_cast<std::ptrdiff_t>(cut));
        const auto part = ctx::compute(pb, pt, pf);
        bool ok = true;
        for (std::size_t i = 0; i < cut; ++i) ok = ok && same(part[i], full[i]);
        CHECK(ok);
    }
    // 2. Future mutation cannot change past features
    {
        auto b2 = b; auto t2 = tk; auto f2 = fd;
        for (std::size_t i = 1000; i < b2.size(); ++i) { b2[i].c *= 1.7; b2[i].h *= 1.7; b2[i].v *= 9; t2[i] *= 9; f2[i] = 0.05; }
        const auto m = ctx::compute(b2, t2, f2);
        bool ok = true;
        for (std::size_t i = 0; i < 1000; ++i) ok = ok && same(m[i], full[i]);
        CHECK(ok);
    }
    // 3. Efficiency ratio: straight line = 1, pure zig-zag ~ 0
    {
        std::vector<Bar> l;
        for (std::size_t i = 0; i < 100; ++i) {
            const std::int64_t t0 = 1577836800000LL + static_cast<std::int64_t>(i) * H4;
            const double c = 100 + static_cast<double>(i);
            l.push_back({t0, t0 + H4, c - 0.5, c + 0.6, c - 0.6, c, 10});
        }
        const auto f = ctx::compute(l, {}, {});
        CHECK(std::abs(f[60].er20 - 1.0) < 1e-12);
        std::vector<Bar> z;
        for (std::size_t i = 0; i < 100; ++i) {
            const std::int64_t t0 = 1577836800000LL + static_cast<std::int64_t>(i) * H4;
            const double c = 100 + (i % 2 ? 1.0 : 0.0);
            z.push_back({t0, t0 + H4, c, c + 0.2, c - 0.2, c, 10});
        }
        const auto fz = ctx::compute(z, {}, {});
        CHECK(fz[60].er20 < 1e-12);
    }
    // 4. Relative volume: constant volume -> 1.0; a 3x spike -> 3.0 (spike excluded from its own baseline)
    {
        std::vector<Bar> v;
        for (std::size_t i = 0; i < 120; ++i) {
            const std::int64_t t0 = 1577836800000LL + static_cast<std::int64_t>(i) * H4;
            v.push_back({t0, t0 + H4, 100, 101, 99, 100, i == 100 ? 30.0 : 10.0});
        }
        const auto f = ctx::compute(v, {}, {});
        CHECK(std::abs(f[99].relvol - 1.0) < 1e-12);
        CHECK(std::abs(f[100].relvol - 3.0) < 1e-12);
        CHECK(std::abs(f[101].relvol - 1.0) < 1e-12);  // median robust to the single spike
        CHECK(f[10].relvol < 0);                        // insufficient history flagged, not guessed
    }
    // 5. Volatility percentile bounds and ordering
    {
        bool ok = true;
        for (const auto& x : full) if (x.atr_pct >= 0) ok = ok && x.atr_pct > 0.0 && x.atr_pct <= 1.0;
        CHECK(ok);
        CHECK(full[100].atr_pct < 0);          // not enough history
        CHECK(full[1400].atr_pct >= 0);
    }
    // 6. MTF: uses only completed prior days. Mutating bars of the current day never changes dtrend on that day.
    {
        auto b3 = b;
        const std::size_t i0 = 900;                      // find the first bar of a day at/after 900
        std::size_t s = i0;
        while ((b3[s].open_ms / 86400000LL) == (b3[s - 1].open_ms / 86400000LL)) ++s;
        const std::int64_t day = b3[s].open_ms / 86400000LL;
        for (std::size_t i = s; i < b3.size() && b3[i].open_ms / 86400000LL == day; ++i) b3[i].c *= 3.0;
        const auto m = ctx::compute(b3, tk, fd);
        CHECK(m[s].dtrend == full[s].dtrend);
        CHECK(m[s + 1].dtrend == full[s + 1].dtrend || b3[s + 1].open_ms / 86400000LL != day);
        CHECK(full[300].dtrend_valid);
        CHECK(!full[50].dtrend_valid);
    }
    // 7. Strong synthetic uptrend -> dtrend=+1 ; downtrend -> -1
    {
        std::vector<Bar> up, dn;
        for (std::size_t i = 0; i < 600; ++i) {
            const std::int64_t t0 = 1577836800000LL + static_cast<std::int64_t>(i) * H4;
            const double cu = 100 * std::pow(1.002, static_cast<double>(i)), cd = 100 * std::pow(0.998, static_cast<double>(i));
            up.push_back({t0, t0 + H4, cu, cu * 1.001, cu * 0.999, cu, 10});
            dn.push_back({t0, t0 + H4, cd, cd * 1.001, cd * 0.999, cd, 10});
        }
        CHECK(ctx::compute(up, {}, {})[599].dtrend == 1);
        CHECK(ctx::compute(dn, {}, {})[599].dtrend == -1);
    }
    // 8. Missing side data -> features flagged unavailable, not fabricated
    {
        const auto f = ctx::compute(b, {}, {});
        CHECK(f[1000].taker < 0 && !f[1000].taker_z_valid && !f[1000].fund_valid);
    }

    // 9. Production boundary rejects malformed inputs before feature calculation.
    {
        auto bad_params = ctx::Params{};
        bad_params.atr_period = 0;
        CHECK(!ctx::valid_params(bad_params));
        CHECK(ctx::compute_checked(b, tk, fd, bad_params).error == "INVALID_CONTEXT_PARAMETERS");

        auto bad_taker = tk;
        bad_taker[20] = b[20].v + 1.0;
        CHECK(ctx::compute_checked(b, bad_taker, fd).error == "INVALID_TAKER_BUY_BASE");

        auto bad_funding = fd;
        bad_funding[30] = std::numeric_limits<double>::quiet_NaN();
        CHECK(ctx::compute_checked(b, tk, bad_funding).error == "NON_FINITE_FUNDING");

        CHECK(ctx::compute_checked(b, std::vector<double>{1.0}, {}).error == "SIDE_DATA_LENGTH_MISMATCH");

        auto bad_bars = b;
        bad_bars[40].h = std::numeric_limits<double>::quiet_NaN();
        CHECK(ctx::compute_checked(bad_bars, {}, {}).error == "INVALID_OHLCV_BAR");

        CHECK(ctx::compute_checked({}, {}, {}).status == "INSUFFICIENT");
        CHECK(ctx::compute_checked(b, tk, fd).status == "OK");
    }
    std::cout << (g_total - g_fail) << "/" << g_total << " checks passed\n";
    return g_fail ? 1 : 0;
}
