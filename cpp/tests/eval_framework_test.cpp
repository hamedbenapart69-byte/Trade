#include "cfss/eval_framework.hpp"
#include <iostream>
using namespace cfss::eval;
namespace {
int checks = 0, failures = 0;
void check(bool ok, const std::string& n) { ++checks; if (!ok) { ++failures; std::cerr << "FAIL: " << n << '\n'; } }
bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

// Deterministic near-gaussian noise (sum of 4 uniforms), unit-ish variance scaling applied by caller.
struct Rng {
    std::mt19937_64 g;
    explicit Rng(std::uint64_t s) : g(s) {}
    double u() { return static_cast<double>(g() % 1000001ULL) / 1e6 - 0.5; }
    double n() { return (u() + u() + u() + u()) * 1.7320508; }  // var ~ 1/12*4*3 = 1
};
Candle mk(std::size_t i, double o, double c, double wick) {
    return {static_cast<std::int64_t>(i) * 3600000LL, o, std::max(o, c) * (1 + wick), std::min(o, c) * (1 - wick), c};
}
// Driftless random walk, bar vol `vol`, small wicks.
std::vector<Candle> walk(std::size_t n, std::uint64_t seed, double vol = 0.004) {
    Rng r(seed);
    std::vector<Candle> b;
    double p = 100;
    for (std::size_t i = 0; i < n; ++i) {
        double c = p * (1 + vol * r.n() * 0.5);
        b.push_back(mk(i, p, c, 0.0005));
        p = c;
    }
    return b;
}
CostModel zero_cost() { CostModel c; c.commission_per_side = 0; c.slippage_per_side = 0; return c; }
std::vector<Candle> flat(std::size_t n, double px = 100) {
    std::vector<Candle> b;
    for (std::size_t i = 0; i < n; ++i) b.push_back({static_cast<std::int64_t>(i) * 3600000LL, px, px, px, px});
    return b;
}
}  // namespace

int main() {
    // 1. numerics
    check(near(norm_cdf(0), 0.5, 1e-12), "cdf(0)");
    check(near(norm_cdf(1.959963984540054), 0.975, 1e-9), "cdf(1.96)");
    check(near(norm_inv(0.975), 1.959963984540054, 1e-7), "inv(0.975)");
    check(near(norm_inv(0.5), 0.0, 1e-9), "inv(0.5)");
    check(near(norm_inv(0.001), -3.090232306167813, 1e-6), "inv(0.001)");
    check(near(norm_inv(norm_cdf(-2.3)), -2.3, 1e-7), "inv(cdf) roundtrip");
    check(std::isnan(norm_inv(1.5)) && std::isinf(norm_inv(0.0)), "inv domain");

    // 2. trade simulator: next-open entry, exact costs
    {
        auto b = flat(10);
        b[3] = {3 * 3600000LL, 100, 100.8, 99.5, 100.5};  // entry bar open 100 after signal at idx 2
        b[4] = {4 * 3600000LL, 100.5, 102, 100.2, 101.5};
        SignalEvent e{2, Dir::LONG, 99.0, 101.0, 5, "T"};
        CostModel c;  // 0.04% + 0.02% per side
        auto t = simulate_trade(b, e, c);
        check(t.has_value(), "sim basic");
        if (t) {
            check(t->entry_idx == 3, "entry is next bar");
            check(near(t->entry_fill, 100 * 1.0002, 1e-12), "entry fill uses next OPEN + slip (not signal close)");
            check(t->exit_reason == "TARGET" && t->exit_idx == 4, "target hit bar 4");
            const double ex = 101.0 * (1 - 0.0002), en = 100 * 1.0002;
            check(near(t->gross_return, (ex - en) / en, 1e-12), "gross exact");
            check(near(t->net_return, (ex - en) / en - 0.0008, 1e-12), "net = gross - 2*commission exact");
            check(near(t->r_multiple, t->net_return / (std::fabs(en - 99.0) / en), 1e-12), "R multiple");
        }
        // short is symmetric
        SignalEvent s{2, Dir::SHORT, 101.0, 99.0, 5, "T"};
        auto ts = simulate_trade(flat(10), s, zero_cost());
        check(!ts.has_value() || ts->exit_reason == "TIME", "flat short -> time exit or none");
    }
    // same-bar stop+target -> stop first
    {
        auto b = flat(6);
        b[3] = {3 * 3600000LL, 100, 103, 97, 100};
        SignalEvent e{2, Dir::LONG, 98.0, 102.0, 3, "T"};
        auto t = simulate_trade(b, e, zero_cost());
        check(t && t->exit_reason == "STOP" && near(t->exit_fill, 98.0, 1e-12), "same-bar stop first");
    }
    // gap through stop fills at open (worse)
    {
        auto b = flat(6);
        b[3] = {3 * 3600000LL, 100, 100, 100, 100};
        b[4] = {4 * 3600000LL, 95, 96, 94, 95};
        SignalEvent e{2, Dir::LONG, 98.0, 0, 3, "T"};
        auto t = simulate_trade(b, e, zero_cost());
        check(t && t->exit_reason == "STOP_GAP" && near(t->exit_fill, 95.0, 1e-12), "gap fills at open");
        check(t && t->net_return < -0.04, "gap loss worse than stop distance");
    }
    // rejections
    {
        auto b = flat(6);
        check(!simulate_trade(b, {5, Dir::LONG, 99, 101, 3, "T"}, zero_cost()), "no next bar");
        check(!simulate_trade(b, {2, Dir::LONG, 101, 102, 3, "T"}, zero_cost()), "stop above long entry rejected");
        check(!simulate_trade(b, {2, Dir::SHORT, 99, 98, 3, "T"}, zero_cost()), "stop below short entry rejected");
        check(!simulate_trade(b, {2, Dir::LONG, 99, 101, 0, "T"}, zero_cost()), "max_hold 0 rejected");
        check(!simulate_trade(b, {2, Dir::LONG, 99, 101, 50, "T"}, zero_cost()), "data ends before holding window");
        check(!simulate_trade(b, {2, Dir::LONG, 0, 101, 3, "T"}, zero_cost()), "non-positive stop rejected");
    }
    // causality: bars after the exit never influence the trade
    {
        auto b = walk(400, 11);
        auto ev = baseline_random(b, 5, 0.1, 0.01, 1.0, 6);
        auto a = simulate_all(b, ev, CostModel{});
        auto b2 = b;
        for (std::size_t i = 300; i < b2.size(); ++i) { b2[i].o *= 3; b2[i].h *= 3; b2[i].l *= 3; b2[i].c *= 3; }
        auto c = simulate_all(b2, ev, CostModel{});
        bool same = true;
        std::size_t compared = 0;
        for (const auto& t : a.trades) {
            if (t.exit_idx >= 300) continue;
            ++compared;
            bool found = false;
            for (const auto& u : c.trades) if (u.signal_idx == t.signal_idx && u.net_return == t.net_return && u.exit_idx == t.exit_idx) found = true;
            same = same && found;
        }
        check(compared > 5 && same, "trades exiting before a mutated future are unchanged");
    }
    // funding applied only with a real series
    {
        auto b = flat(8);
        std::vector<double> f(8, 0.001);
        SignalEvent e{1, Dir::LONG, 99, 0, 3, "T"};
        auto t0 = simulate_trade(b, e, zero_cost());
        auto t1 = simulate_trade(b, e, zero_cost(), &f);
        check(t0 && t1 && near(t0->net_return - t1->net_return, 0.003, 1e-12), "long pays funding on 3 held bars");
        std::vector<double> bad(3, 0.0);
        check(!simulate_trade(b, e, zero_cost(), &bad), "funding length mismatch rejected");
    }
    // cost monotonicity
    {
        auto b = walk(600, 3);
        auto ev = baseline_random(b, 9, 0.08, 0.01, 1.5, 8);
        auto lo = summarize(simulate_all(b, ev, zero_cost()).trades);
        auto hi = summarize(simulate_all(b, ev, CostModel{}).trades);
        check(lo.n == hi.n && lo.expectancy > hi.expectancy, "costs reduce expectancy");
        check(near(lo.expectancy - hi.expectancy, 0.0008 + 2 * 0.0002 * 1.0, 0.0006), "cost drag ~ 2*(commission+slippage) per trade");
    }

    // 3. statistics
    {
        auto w = wilson_ci(50, 100);
        check(w.lo < 0.5 && w.hi > 0.5 && near((w.lo + w.hi) / 2, 0.5, 0.01), "wilson centred");
        check(wilson_ci(0, 0).lo == 0 && wilson_ci(0, 0).hi == 1, "wilson n=0");
        std::vector<Trade> ts;
        for (int i = 0; i < 40; ++i) { Trade t; t.net_return = (i % 2 == 0) ? 0.02 : -0.01; ts.push_back(t); }
        auto s = summarize(ts);
        check(s.n == 40 && near(s.win_rate, 0.5, 1e-12), "WR");
        check(near(s.profit_factor, 2.0, 1e-12), "PF exact 2.0");
        check(near(s.expectancy, 0.005, 1e-12), "expectancy");
        check(near(s.max_drawdown, 0.01, 1e-12), "maxDD additive");
        check(s.expectancy_ci.lo < 0.005 && s.expectancy_ci.hi > 0.005, "bootstrap CI contains mean");
        auto s2 = summarize(ts);
        check(s2.expectancy_ci.lo == s.expectancy_ci.lo && s2.pf_ci.hi == s.pf_ci.hi, "bootstrap deterministic");
        std::vector<Trade> winners(35);
        for (auto& t : winners) t.net_return = 0.01;
        auto sw = summarize(winners);
        check(sw.pf_infinite && sw.win_rate == 1.0, "no-loss PF flagged infinite");
        check(summarize({}).n == 0, "empty summarize safe");
    }

    // 4. DSR
    {
        Summary s; s.n = 200; s.sharpe_per_trade = 0.15; s.skew = 0; s.kurt = 3;
        const double z1 = dsr_z(s, 1, 0.0);
        const double plain = 0.15 * std::sqrt(199.0) / std::sqrt(1 + 0.5 * 0.15 * 0.15 * 2.0 / 1.0 * 1.0 * 0.5 * 2.0);  // (k-1)/4 = 0.5
        (void)plain;
        check(near(z1, 0.15 * std::sqrt(199.0) / std::sqrt(1.0 + 0.5 * 0.15 * 0.15), 1e-9), "N=1 equals plain PSR z");
        double prev = z1;
        bool mono = true;
        for (std::size_t N : {2u, 5u, 20u, 100u, 1000u}) {
            double z = dsr_z(s, N, 0.01);
            mono = mono && z < prev;
            prev = z;
        }
        check(mono, "DSR_Z strictly decreases with number of trials");
        check(expected_max_sharpe(1, 0.5) == 0.0, "no deflation for one trial");
        check(expected_max_sharpe(100, 0.01) > expected_max_sharpe(10, 0.01), "E[max SR] grows with N");
        check(psr_z(0.1, 1, 0, 3, 0) == 0.0, "T<2 safe");
    }

    // 5. PBO
    {
        Rng r(77);
        std::vector<std::vector<double>> noise(10, std::vector<double>(640));
        for (auto& c : noise) for (auto& x : c) x = r.n() * 0.01;
        auto p = pbo_cscv(noise, 16);
        check(p.valid && p.combos == 12870, "CSCV combos C(16,8)");
        check(p.pbo > 0.35 && p.pbo < 0.65, "PBO of pure noise near 0.5");
        auto planted = noise;
        for (auto& x : planted[0]) x += 0.005;  // strong persistent edge in config 0
        auto q = pbo_cscv(planted, 16);
        check(q.valid && q.pbo < 0.15, "PBO small when one config truly dominates");
        check(!pbo_cscv({noise[0]}, 16).valid, "PBO needs >= 2 configs");
        check(!pbo_cscv(noise, 15).valid, "PBO needs even S");
        std::vector<std::vector<double>> shortp(3, std::vector<double>(20));
        check(!pbo_cscv(shortp, 16).valid, "PBO insufficient periods");
    }

    // 6. Brier
    {
        auto c = brier_score({0.9, 0.1, 0.8, 0.3}, {1, 0, 1, 0});
        check(c && near(c->brier, (0.01 + 0.01 + 0.04 + 0.09) / 4.0, 1e-12), "Brier exact");
        check(!brier_score({1.2}, {1}), "Brier rejects p>1");
        check(!brier_score({0.5}, {2}), "Brier rejects non-binary outcome");
        check(!brier_score({}, {}), "Brier rejects empty");
    }

    // 7. walk-forward
    {
        for (bool anchored : {true, false}) {
            auto f = make_folds(1000, 300, 100, 10, anchored);
            check(f.size() == 6, "fold count");
            check(folds_are_leak_free(f, 1000, 10), "folds leak-free");
            check(!anchored || f.back().train_begin == 0, "anchored begins at 0");
            check(anchored || (f.back().train_end - f.back().train_begin == 300), "rolling length fixed");
        }
        auto f = make_folds(1000, 300, 100, 10, false);
        auto bad = f; bad[1].train_end = bad[1].test_begin;  // zero embargo
        check(!folds_are_leak_free(bad, 1000, 10), "checker rejects missing embargo");
        bad = f; bad[2].test_begin = bad[1].test_end - 1;
        check(!folds_are_leak_free(bad, 1000, 10), "checker rejects overlapping OOS");
        bad = f; bad.back().test_end = 2000;
        check(!folds_are_leak_free(bad, 1000, 10), "checker rejects window beyond data");
        check(make_folds(100, 300, 100, 0, true).empty(), "not enough data -> no folds");
        std::vector<Trade> all(3);
        all[0].signal_idx = 10; all[0].exit_idx = 15;
        all[1].signal_idx = 18; all[1].exit_idx = 25;  // crosses window end 20
        all[2].signal_idx = 25; all[2].exit_idx = 28;  // outside
        auto w = trades_in_window(all, 10, 20);
        check(w.trades.size() == 1 && w.discarded_crossing == 1, "label horizon cannot leak across window end");
    }

    // 8. gates (thresholds never move)
    {
        Summary good; good.n = 100; good.win_rate = 0.55; good.profit_factor = 1.5;
        PboResult p; p.valid = true; p.pbo = 0.3;
        check(evaluate_gates(good, p, 1.5).verdict == "PASS", "gates pass");
        check(evaluate_gates(good, p, 1.0).verdict == "FAIL", "DSR_Z == 1.00 is not > 1.00");
        auto g2 = good; g2.profit_factor = 1.40;
        check(evaluate_gates(g2, p, 1.5).verdict == "FAIL", "PF == 1.40 is not > 1.40");
        auto g3 = good; g3.win_rate = 0.50;
        check(evaluate_gates(g3, p, 1.5).verdict == "FAIL", "WR == 0.50 is not > 0.50");
        PboResult p2 = p; p2.pbo = 0.40;
        check(evaluate_gates(good, p2, 1.5).verdict == "FAIL", "PBO == 0.40 is not < 0.40");
        check(evaluate_gates(good, PboResult{}, 1.5).verdict == "FAIL", "unavailable PBO can never PASS");
        auto small = good; small.n = 29;
        check(evaluate_gates(small, p, 5.0).verdict == "INSUFFICIENT_SAMPLE", "n<30 -> INSUFFICIENT_SAMPLE");
    }

    // 9. baselines + ablation
    {
        auto b = walk(20000, 2024);
        auto ev = baseline_random(b, 1, 0.05, 0.01, 1.0, 6);
        auto s = summarize(simulate_all(b, ev, CostModel{}).trades);
        check(s.n > 500, "random baseline has a large sample");
        check(s.profit_factor < 1.0 && s.expectancy < 0, "random entries lose after costs on a driftless walk");
        check(s.expectancy_ci.hi < 0.0005, "random baseline expectancy CI excludes a positive edge");
        auto sma = baseline_sma_trend(b, 20, 0.01, 1.0, 6);
        check(!sma.empty(), "sma baseline emits");
        for (const auto& e : sma) if (e.signal_idx + 1 >= b.size()) { check(false, "sma baseline stays causal"); break; }
    }
    {
        // planted edge (module EDGE) vs noise (module NOISE) in alternating 12-bar blocks
        Rng r(555);
        std::vector<Candle> b;
        std::vector<SignalEvent> ev;
        double p = 100;
        for (std::size_t blk = 0; blk < 300; ++blk) {
            for (std::size_t k = 0; k < 12; ++k) {
                const std::size_t i = blk * 12 + k;
                double ret = 0.002 * r.n() * 0.5;
                if (k == 1) ret = (r.u() + 0.5 < 0.7) ? 0.012 : -0.012;  // planted: 70% up
                double c = p * (1 + ret);
                b.push_back(mk(i, p, c, 0.0015));
                p = c;
            }
            const std::size_t s = blk * 12;
            const double px = b[s].c;
            // EDGE signal at bar s (entry on s+1 = planted bar)
            ev.push_back({s, Dir::LONG, px * 0.99, px * 1.012, 3, "EDGE"});
            // NOISE signal mid-block, random direction
            const std::size_t m = s + 6;
            const bool lng = (r.g() & 1ULL) != 0;
            const double pm = b[m].c;
            ev.push_back({m, lng ? Dir::LONG : Dir::SHORT, lng ? pm * 0.99 : pm * 1.01, lng ? pm * 1.012 : pm * 0.988, 4, "NOISE"});
        }
        auto sim = simulate_all(b, ev, CostModel{});
        auto rows = ablate(sim.trades);
        std::string ve, vn;
        for (const auto& row : rows) { if (row.module == "EDGE") ve = row.verdict; if (row.module == "NOISE") vn = row.verdict; }
        check(ve == "ADDS_VALUE", "ablation: planted edge module ADDS_VALUE (got " + ve + ")");
        check(vn == "NO_MEASURABLE_VALUE", "ablation: noise module NO_MEASURABLE_VALUE (got " + vn + ")");
        // tiny module -> insufficient sample, never ADDS_VALUE
        std::vector<Trade> tiny;
        for (int i = 0; i < 100; ++i) { Trade t; t.module = "BIG"; t.net_return = 0.001; tiny.push_back(t); }
        for (int i = 0; i < 5; ++i) { Trade t; t.module = "SMALL"; t.net_return = 0.5; tiny.push_back(t); }
        for (const auto& row : ablate(tiny)) if (row.module == "SMALL") check(row.verdict == "INSUFFICIENT_SAMPLE", "small module insufficient sample");

        // full OOS pipeline on the planted series is deterministic and well-formed
        auto folds = make_folds(b.size(), 1200, 600, 6, false);
        check(!folds.empty() && folds_are_leak_free(folds, b.size(), 6), "pipeline folds");
        std::vector<Trade> oos;
        for (const auto& f : folds) { auto w = trades_in_window(sim.trades, f.test_begin, f.test_end); oos.insert(oos.end(), w.trades.begin(), w.trades.end()); }
        auto so = summarize(oos);
        PboResult pb; pb.valid = true; pb.pbo = 0.1;
        auto g = evaluate_gates(so, pb, dsr_z(so, 2, 0.001));
        auto j1 = report_json(so, pb, dsr_z(so, 2, 0.001), 2, g, CostModel{}, false).dump();
        auto j2 = report_json(so, pb, dsr_z(so, 2, 0.001), 2, g, CostModel{}, false).dump();
        check(j1 == j2, "report is byte-deterministic");
        check(j1.find("\"funding\":\"UNAVAILABLE\"") != std::string::npos, "funding labelled UNAVAILABLE when not supplied");
        check(j1.find("PER_SIDE") != std::string::npos, "cost basis declared");
        std::cout << "planted OOS: n=" << so.n << " WR=" << so.win_rate << " PF=" << so.profit_factor << " verdict=" << g.verdict << '\n';
    }

    std::cout << "eval_framework_tests checks=" << checks << " failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
