#pragma once
// CFSS Evaluation Framework v1 (EF v1).
// Pure computation: no I/O, no network, no dependency on the analytical core, C10, risk gate or Telegram.
// Pre-registered rules are in docs/plans/2026-12-08-evaluation-framework-slrp-v1.md.
// V21 gates are constants and are never parameters.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace cfss::eval {

constexpr const char* kEvalVersion = "eval-framework-1.0.0";

// ---- V21 hard gates (constants, not tunables) ----
constexpr double kGateWinRate = 0.50;   // OOS WR  > 0.50
constexpr double kGateProfitFactor = 1.40;  // OOS PF  > 1.40
constexpr double kGatePbo = 0.40;       // PBO     < 0.40
constexpr double kGateDsrZ = 1.00;      // DSR_Z   > 1.00
constexpr std::size_t kMinTrades = 30;  // below this: INSUFFICIENT_SAMPLE, never PASS

struct Candle {
    std::int64_t t_open_ms{0};
    double o{0}, h{0}, l{0}, c{0};
};

enum class Dir { LONG = 1, SHORT = -1 };

struct SignalEvent {
    std::size_t signal_idx{0};  // bar whose CLOSE confirmed the signal
    Dir dir{Dir::LONG};
    double stop_price{0};
    double target_price{0};     // <= 0 means no target (exit by stop or time)
    std::size_t max_hold{0};    // bars after entry bar; 0 is invalid
    std::string module;         // provenance for ablation
};

struct CostModel {
    double commission_per_side{0.0004};
    double slippage_per_side{0.0002};
    // Documented interpretation. Round-trip reading is intentionally not offered.
    const char* basis{"PER_SIDE"};
};

struct Trade {
    std::size_t signal_idx{0}, entry_idx{0}, exit_idx{0};
    Dir dir{Dir::LONG};
    double entry_fill{0}, exit_fill{0};
    double gross_return{0}, net_return{0}, r_multiple{0};
    std::string exit_reason;
    std::string module;
};

// ---------------- numerics ----------------
inline double norm_cdf(double x) { return 0.5 * std::erfc(-x / std::sqrt(2.0)); }

// Acklam's algorithm with one Halley refinement step.
inline double norm_inv(double p) {
    if (!(p > 0.0 && p < 1.0)) {
        if (p == 0.0) return -std::numeric_limits<double>::infinity();
        if (p == 1.0) return std::numeric_limits<double>::infinity();
        return std::numeric_limits<double>::quiet_NaN();
    }
    static const double a[] = {-3.969683028665376e+01, 2.209460984245205e+02, -2.759285104469687e+02,
                               1.383577518672690e+02,  -3.066479806614716e+01, 2.506628277459239e+00};
    static const double b[] = {-5.447609879822406e+01, 1.615858368580409e+02, -1.556989798598866e+02,
                               6.680131188771972e+01,  -1.328068155288572e+01};
    static const double c[] = {-7.784894002430293e-03, -3.223964580411365e-01, -2.400758277161838e+00,
                               -2.549732539343734e+00, 4.374664141464968e+00,  2.938163982698783e+00};
    static const double d[] = {7.784695709041462e-03, 3.224671290700398e-01, 2.445134137142996e+00,
                               3.754408661907416e+00};
    const double plow = 0.02425, phigh = 1 - plow;
    double x;
    if (p < plow) {
        double q = std::sqrt(-2 * std::log(p));
        x = (((((c[0] * q + c[1]) * q + c[2]) * q + c[3]) * q + c[4]) * q + c[5]) /
            ((((d[0] * q + d[1]) * q + d[2]) * q + d[3]) * q + 1);
    } else if (p <= phigh) {
        double q = p - 0.5, r = q * q;
        x = (((((a[0] * r + a[1]) * r + a[2]) * r + a[3]) * r + a[4]) * r + a[5]) * q /
            (((((b[0] * r + b[1]) * r + b[2]) * r + b[3]) * r + b[4]) * r + 1);
    } else {
        double q = std::sqrt(-2 * std::log(1 - p));
        x = -(((((c[0] * q + c[1]) * q + c[2]) * q + c[3]) * q + c[4]) * q + c[5]) /
            ((((d[0] * q + d[1]) * q + d[2]) * q + d[3]) * q + 1);
    }
    double e = norm_cdf(x) - p;
    double u = e * std::sqrt(2 * M_PI) * std::exp(x * x / 2);
    return x - u / (1 + x * u / 2);
}

inline double mean_of(const std::vector<double>& v) {
    if (v.empty()) return 0.0;
    double s = 0;
    for (double x : v) s += x;
    return s / static_cast<double>(v.size());
}
inline double stdev_of(const std::vector<double>& v) {  // sample stdev, 0 when n<2
    if (v.size() < 2) return 0.0;
    double m = mean_of(v), s = 0;
    for (double x : v) s += (x - m) * (x - m);
    return std::sqrt(s / static_cast<double>(v.size() - 1));
}

// ---------------- trade simulation ----------------
// Returns nullopt when the event cannot be executed realistically (no next bar, bad stop side,
// stop already breached at the entry open, invalid parameters). Uses ONLY bars at or before the exit bar.
inline std::optional<Trade> simulate_trade(const std::vector<Candle>& bars, const SignalEvent& ev,
                                           const CostModel& cost,
                                           const std::vector<double>* funding_per_bar = nullptr) {
    if (ev.max_hold == 0) return std::nullopt;
    const std::size_t entry_idx = ev.signal_idx + 1;
    if (entry_idx >= bars.size()) return std::nullopt;
    const double sgn = ev.dir == Dir::LONG ? 1.0 : -1.0;
    const double open = bars[entry_idx].o;
    if (!(open > 0) || !(ev.stop_price > 0)) return std::nullopt;
    const double entry_fill = open * (1.0 + sgn * cost.slippage_per_side);
    // stop must be on the losing side of the entry fill
    if (sgn * (entry_fill - ev.stop_price) <= 0) return std::nullopt;
    if (ev.target_price > 0 && sgn * (ev.target_price - entry_fill) <= 0) return std::nullopt;
    const double risk_frac = std::fabs(entry_fill - ev.stop_price) / entry_fill;

    std::size_t exit_idx = entry_idx;
    double exit_px = 0;
    std::string reason;
    const std::size_t last = std::min(bars.size() - 1, entry_idx + ev.max_hold - 1);
    for (std::size_t i = entry_idx; i <= last; ++i) {
        const Candle& b = bars[i];
        const bool stop_hit = sgn > 0 ? b.l <= ev.stop_price : b.h >= ev.stop_price;
        const bool tgt_hit = ev.target_price > 0 && (sgn > 0 ? b.h >= ev.target_price : b.l <= ev.target_price);
        if (stop_hit) {  // stop first when both are inside one bar (conservative)
            // gap through the stop fills at the open, which is worse than the stop
            const bool gapped = sgn > 0 ? b.o < ev.stop_price : b.o > ev.stop_price;
            exit_px = gapped ? b.o : ev.stop_price;
            exit_idx = i;
            reason = gapped ? "STOP_GAP" : "STOP";
            break;
        }
        if (tgt_hit) {
            exit_px = ev.target_price;
            exit_idx = i;
            reason = "TARGET";
            break;
        }
        if (i == last) {
            if (i - entry_idx + 1 < ev.max_hold) return std::nullopt;  // data ended before the holding window
            exit_px = b.c;
            exit_idx = i;
            reason = "TIME";
        }
    }
    if (reason.empty()) return std::nullopt;
    const double exit_fill = exit_px * (1.0 - sgn * cost.slippage_per_side);
    const double gross = sgn * (exit_fill - entry_fill) / entry_fill;
    double funding = 0;
    if (funding_per_bar) {
        if (funding_per_bar->size() != bars.size()) return std::nullopt;
        for (std::size_t i = entry_idx; i <= exit_idx; ++i) funding += sgn * (*funding_per_bar)[i];
    }
    Trade t;
    t.signal_idx = ev.signal_idx;
    t.entry_idx = entry_idx;
    t.exit_idx = exit_idx;
    t.dir = ev.dir;
    t.entry_fill = entry_fill;
    t.exit_fill = exit_fill;
    t.gross_return = gross;
    t.net_return = gross - 2.0 * cost.commission_per_side - funding;
    t.r_multiple = t.net_return / risk_frac;
    t.exit_reason = reason;
    t.module = ev.module;
    return t;
}

struct SimResult {
    std::vector<Trade> trades;
    std::size_t rejected{0};
};
inline SimResult simulate_all(const std::vector<Candle>& bars, const std::vector<SignalEvent>& evs,
                              const CostModel& cost, const std::vector<double>* funding = nullptr) {
    SimResult r;
    for (const auto& e : evs) {
        auto t = simulate_trade(bars, e, cost, funding);
        if (t) r.trades.push_back(*t);
        else ++r.rejected;
    }
    return r;
}

// ---------------- statistics ----------------
struct Interval {
    double lo{0}, hi{0};
};

inline Interval wilson_ci(std::size_t wins, std::size_t n, double z = 1.959963984540054) {
    if (n == 0) return {0, 1};
    const double p = static_cast<double>(wins) / static_cast<double>(n), nn = static_cast<double>(n);
    const double den = 1 + z * z / nn;
    const double centre = (p + z * z / (2 * nn)) / den;
    const double half = z * std::sqrt(p * (1 - p) / nn + z * z / (4 * nn * nn)) / den;
    return {std::max(0.0, centre - half), std::min(1.0, centre + half)};
}

// Deterministic, platform-independent resampling index (no std distributions).
inline std::size_t rng_index(std::mt19937_64& g, std::size_t n) { return static_cast<std::size_t>(g() % n); }

inline std::size_t q_lo(std::size_t B) { return static_cast<std::size_t>(0.025 * static_cast<double>(B - 1)); }
inline std::size_t q_hi(std::size_t B) { return static_cast<std::size_t>(0.975 * static_cast<double>(B - 1)); }

inline Interval bootstrap_mean_ci(const std::vector<double>& x, std::uint64_t seed, std::size_t B = 2000) {
    if (x.empty()) return {0, 0};
    std::mt19937_64 g(seed);
    std::vector<double> means;
    means.reserve(B);
    for (std::size_t b = 0; b < B; ++b) {
        double s = 0;
        for (std::size_t i = 0; i < x.size(); ++i) s += x[rng_index(g, x.size())];
        means.push_back(s / static_cast<double>(x.size()));
    }
    std::sort(means.begin(), means.end());
    return {means[q_lo(B)], means[q_hi(B)]};
}

inline Interval bootstrap_pf_ci(const std::vector<double>& x, std::uint64_t seed, std::size_t B = 2000) {
    if (x.empty()) return {0, 0};
    std::mt19937_64 g(seed);
    std::vector<double> pfs;
    pfs.reserve(B);
    for (std::size_t b = 0; b < B; ++b) {
        double w = 0, l = 0;
        for (std::size_t i = 0; i < x.size(); ++i) {
            double v = x[rng_index(g, x.size())];
            (v > 0 ? w : l) += std::fabs(v);
        }
        pfs.push_back(l > 0 ? w / l : (w > 0 ? 1e9 : 0.0));
    }
    std::sort(pfs.begin(), pfs.end());
    return {pfs[q_lo(B)], pfs[q_hi(B)]};
}

// Bootstrap CI of (mean(a) - mean(b)); independent resampling of the two sets.
inline Interval bootstrap_mean_diff_ci(const std::vector<double>& a, const std::vector<double>& b,
                                       std::uint64_t seed, std::size_t B = 2000) {
    if (a.empty() || b.empty()) return {0, 0};
    std::mt19937_64 g(seed);
    std::vector<double> d;
    d.reserve(B);
    for (std::size_t k = 0; k < B; ++k) {
        double sa = 0, sb = 0;
        for (std::size_t i = 0; i < a.size(); ++i) sa += a[rng_index(g, a.size())];
        for (std::size_t i = 0; i < b.size(); ++i) sb += b[rng_index(g, b.size())];
        d.push_back(sa / static_cast<double>(a.size()) - sb / static_cast<double>(b.size()));
    }
    std::sort(d.begin(), d.end());
    return {d[q_lo(B)], d[q_hi(B)]};
}

struct Summary {
    std::size_t n{0}, wins{0};
    double win_rate{0}, profit_factor{0}, expectancy{0}, avg_win{0}, avg_loss{0};
    double sharpe_per_trade{0}, max_drawdown{0}, skew{0}, kurt{3}, total_return{0};
    bool pf_infinite{false};
    Interval win_rate_ci{0, 1}, expectancy_ci{0, 0}, pf_ci{0, 0};
};

// Max drawdown on the additive equity curve of per-trade net returns (fixed notional per trade).
inline double max_drawdown_additive(const std::vector<double>& r) {
    double eq = 0, peak = 0, mdd = 0;
    for (double x : r) {
        eq += x;
        peak = std::max(peak, eq);
        mdd = std::max(mdd, peak - eq);
    }
    return mdd;
}

inline Summary summarize(const std::vector<Trade>& trades, std::uint64_t seed = 20261208ULL) {
    Summary s;
    std::vector<double> r;
    r.reserve(trades.size());
    for (const auto& t : trades) r.push_back(t.net_return);
    s.n = r.size();
    if (s.n == 0) return s;
    double w = 0, l = 0;
    std::size_t nw = 0, nl = 0;
    for (double x : r) {
        if (x > 0) { w += x; ++nw; }
        else { l += -x; ++nl; }
    }
    s.wins = nw;
    s.win_rate = static_cast<double>(nw) / static_cast<double>(s.n);
    s.expectancy = mean_of(r);
    s.total_return = s.expectancy * static_cast<double>(s.n);
    s.avg_win = nw ? w / static_cast<double>(nw) : 0;
    s.avg_loss = nl ? l / static_cast<double>(nl) : 0;
    s.pf_infinite = (l == 0 && w > 0);
    s.profit_factor = l > 0 ? w / l : 0.0;
    const double sd = stdev_of(r);
    s.sharpe_per_trade = sd > 0 ? s.expectancy / sd : 0.0;
    s.max_drawdown = max_drawdown_additive(r);
    if (sd > 0 && s.n >= 3) {
        double m = s.expectancy, m3 = 0, m4 = 0;
        for (double x : r) { double z = (x - m); m3 += z * z * z; m4 += z * z * z * z; }
        const double nn = static_cast<double>(s.n);
        const double sig = std::sqrt([&] { double v = 0; for (double x : r) v += (x - m) * (x - m); return v / nn; }());
        if (sig > 0) { s.skew = (m3 / nn) / (sig * sig * sig); s.kurt = (m4 / nn) / (sig * sig * sig * sig); }
    }
    s.win_rate_ci = wilson_ci(nw, s.n);
    s.expectancy_ci = bootstrap_mean_ci(r, seed);
    s.pf_ci = bootstrap_pf_ci(r, seed + 1);
    return s;
}

// ---- Deflated Sharpe (Bailey & Lopez de Prado) ----
inline double expected_max_sharpe(std::size_t n_trials, double var_sr_trials) {
    if (n_trials <= 1) return 0.0;
    const double g = 0.5772156649015329, e = 2.718281828459045, N = static_cast<double>(n_trials);
    return std::sqrt(std::max(0.0, var_sr_trials)) *
           ((1 - g) * norm_inv(1 - 1.0 / N) + g * norm_inv(1 - 1.0 / (N * e)));
}
// z-score of the observed (non-annualised, per-observation) Sharpe vs a benchmark Sharpe.
inline double psr_z(double sr, std::size_t T, double skew, double kurt_raw, double sr_benchmark) {
    if (T < 2) return 0.0;
    const double den2 = 1.0 - skew * sr + (kurt_raw - 1.0) / 4.0 * sr * sr;
    if (!(den2 > 0)) return 0.0;
    return (sr - sr_benchmark) * std::sqrt(static_cast<double>(T) - 1.0) / std::sqrt(den2);
}
inline double dsr_z(const Summary& s, std::size_t n_trials, double var_sr_trials) {
    return psr_z(s.sharpe_per_trade, s.n, s.skew, s.kurt, expected_max_sharpe(n_trials, var_sr_trials));
}

// ---- PBO via CSCV ----
// perf[config][t]: per-period returns, equal length. S even. Metric = Sharpe (mean/std).
struct PboResult {
    double pbo{std::numeric_limits<double>::quiet_NaN()};
    std::size_t combos{0}, configs{0}, periods_used{0};
    bool valid{false};
    std::string reason;
};
inline PboResult pbo_cscv(const std::vector<std::vector<double>>& perf, std::size_t S = 16) {
    PboResult r;
    r.configs = perf.size();
    if (perf.size() < 2) { r.reason = "NEED_AT_LEAST_2_CONFIGS"; return r; }
    const std::size_t T = perf[0].size();
    for (const auto& p : perf) if (p.size() != T) { r.reason = "UNEQUAL_LENGTH"; return r; }
    if (S < 2 || S % 2 != 0 || T < S * 2) { r.reason = "INSUFFICIENT_PERIODS"; return r; }
    const std::size_t blk = T / S;
    r.periods_used = blk * S;
    const std::size_t half = S / 2;
    std::vector<std::size_t> sel(S);
    for (std::size_t i = 0; i < S; ++i) sel[i] = i < half ? 1 : 0;  // combinations via prev_permutation
    std::sort(sel.begin(), sel.end());
    auto sharpe = [&](const std::vector<double>& x, const std::vector<char>& in_mask) {
        std::vector<double> v;
        for (std::size_t b = 0; b < S; ++b)
            if (in_mask[b]) v.insert(v.end(), x.begin() + static_cast<std::ptrdiff_t>(b * blk),
                                     x.begin() + static_cast<std::ptrdiff_t>((b + 1) * blk));
        const double sd = stdev_of(v);
        return sd > 0 ? mean_of(v) / sd : 0.0;
    };
    std::size_t below = 0, total = 0;
    do {
        std::vector<char> is(S), oos(S);
        for (std::size_t b = 0; b < S; ++b) { is[b] = sel[b] ? 1 : 0; oos[b] = sel[b] ? 0 : 1; }
        std::vector<double> sis(perf.size()), soos(perf.size());
        for (std::size_t c = 0; c < perf.size(); ++c) { sis[c] = sharpe(perf[c], is); soos[c] = sharpe(perf[c], oos); }
        std::size_t best = 0;
        for (std::size_t c = 1; c < perf.size(); ++c) if (sis[c] > sis[best]) best = c;  // ties -> lowest index
        std::size_t rank = 1;  // 1 = worst OOS
        for (std::size_t c = 0; c < perf.size(); ++c) if (soos[c] < soos[best]) ++rank;
        const double omega = static_cast<double>(rank) / (static_cast<double>(perf.size()) + 1.0);
        const double lambda = std::log(omega / (1.0 - omega));
        if (lambda <= 0) ++below;
        ++total;
    } while (std::next_permutation(sel.begin(), sel.end()));
    r.combos = total;
    r.pbo = static_cast<double>(below) / static_cast<double>(total);
    r.valid = true;
    return r;
}

// ---- Brier / calibration ----
struct Calibration {
    double brier{0};
    std::size_t n{0};
    std::vector<std::array<double, 3>> bins;  // {mean_forecast, observed_freq, count}
};
inline std::optional<Calibration> brier_score(const std::vector<double>& p, const std::vector<int>& outcome,
                                              std::size_t nbins = 10) {
    if (p.empty() || p.size() != outcome.size() || nbins == 0) return std::nullopt;
    Calibration c;
    c.n = p.size();
    std::vector<double> sp(nbins, 0), so(nbins, 0), cnt(nbins, 0);
    double s = 0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        if (!(p[i] >= 0 && p[i] <= 1) || (outcome[i] != 0 && outcome[i] != 1)) return std::nullopt;
        const double d = p[i] - outcome[i];
        s += d * d;
        std::size_t b = std::min(nbins - 1, static_cast<std::size_t>(p[i] * static_cast<double>(nbins)));
        sp[b] += p[i]; so[b] += outcome[i]; cnt[b] += 1;
    }
    c.brier = s / static_cast<double>(p.size());
    for (std::size_t b = 0; b < nbins; ++b)
        if (cnt[b] > 0) c.bins.push_back({sp[b] / cnt[b], so[b] / cnt[b], cnt[b]});
    return c;
}

// ---------------- walk-forward ----------------
struct Fold {
    std::size_t train_begin{0}, train_end{0};  // half-open
    std::size_t test_begin{0}, test_end{0};    // half-open
};
// Anchored (train_begin fixed at 0) or rolling. embargo bars separate train end and test begin.
inline std::vector<Fold> make_folds(std::size_t total, std::size_t train_len, std::size_t test_len,
                                    std::size_t embargo, bool anchored) {
    std::vector<Fold> f;
    if (train_len == 0 || test_len == 0) return f;
    std::size_t test_begin = train_len + embargo;
    std::size_t k = 0;
    while (test_begin + test_len <= total) {
        Fold x;
        x.test_begin = test_begin;
        x.test_end = test_begin + test_len;
        x.train_end = test_begin - embargo;
        x.train_begin = anchored ? 0 : x.train_end - train_len;
        f.push_back(x);
        ++k;
        test_begin = train_len + embargo + k * test_len;
    }
    return f;
}
// Independent leak checker (does not reuse make_folds logic).
inline bool folds_are_leak_free(const std::vector<Fold>& f, std::size_t total, std::size_t embargo) {
    for (std::size_t i = 0; i < f.size(); ++i) {
        const Fold& x = f[i];
        if (!(x.train_begin < x.train_end && x.test_begin < x.test_end)) return false;
        if (x.test_end > total) return false;
        if (x.train_end + embargo > x.test_begin) return false;  // train must end `embargo` bars before test
        if (i > 0) {
            if (x.test_begin < f[i - 1].test_end) return false;  // OOS windows disjoint and ordered
            if (x.train_end < f[i - 1].train_end) return false;  // time never goes backwards
        }
    }
    return true;
}
// Trades belong to a window iff the signal AND the exit are inside it (label horizon cannot leak out).
struct WindowTrades {
    std::vector<Trade> trades;
    std::size_t discarded_crossing{0};
};
inline WindowTrades trades_in_window(const std::vector<Trade>& all, std::size_t begin, std::size_t end) {
    WindowTrades w;
    for (const auto& t : all) {
        if (t.signal_idx < begin || t.signal_idx >= end) continue;
        if (t.exit_idx >= end) { ++w.discarded_crossing; continue; }
        w.trades.push_back(t);
    }
    return w;
}

// ---------------- gates ----------------
struct GateReport {
    std::string verdict;  // PASS | FAIL | INSUFFICIENT_SAMPLE
    bool wr_ok{false}, pf_ok{false}, pbo_ok{false}, dsr_ok{false};
    bool pbo_available{false};
    std::vector<std::string> failed;
};
inline GateReport evaluate_gates(const Summary& oos, const PboResult& pbo, double dsr_z_value) {
    GateReport g;
    if (oos.n < kMinTrades) { g.verdict = "INSUFFICIENT_SAMPLE"; return g; }
    g.wr_ok = oos.win_rate > kGateWinRate;
    g.pf_ok = (oos.pf_infinite || oos.profit_factor > kGateProfitFactor);
    g.pbo_available = pbo.valid;
    g.pbo_ok = pbo.valid && pbo.pbo < kGatePbo;  // unavailable PBO can never pass
    g.dsr_ok = dsr_z_value > kGateDsrZ;
    if (!g.wr_ok) g.failed.push_back("WIN_RATE");
    if (!g.pf_ok) g.failed.push_back("PROFIT_FACTOR");
    if (!g.pbo_ok) g.failed.push_back(pbo.valid ? "PBO" : "PBO_UNAVAILABLE");
    if (!g.dsr_ok) g.failed.push_back("DSR_Z");
    g.verdict = g.failed.empty() ? "PASS" : "FAIL";
    return g;
}

// ---------------- ablation ----------------
struct AblationRow {
    std::string module;
    std::size_t n_with{0}, n_without{0}, n_module{0};
    double expectancy_with{0}, expectancy_without{0}, delta{0};
    Interval delta_ci{0, 0};
    std::string verdict;  // ADDS_VALUE | NO_MEASURABLE_VALUE | INSUFFICIENT_SAMPLE
};
inline std::vector<AblationRow> ablate(const std::vector<Trade>& trades, std::uint64_t seed = 7) {
    std::set<std::string> mods;
    for (const auto& t : trades) mods.insert(t.module);
    std::vector<double> full;
    for (const auto& t : trades) full.push_back(t.net_return);
    std::vector<AblationRow> rows;
    for (const auto& m : mods) {
        AblationRow r;
        r.module = m;
        std::vector<double> without;
        for (const auto& t : trades) if (t.module != m) without.push_back(t.net_return);
        r.n_with = full.size();
        r.n_without = without.size();
        r.n_module = full.size() - without.size();
        r.expectancy_with = mean_of(full);
        r.expectancy_without = mean_of(without);
        r.delta = r.expectancy_with - r.expectancy_without;
        if (r.n_module < kMinTrades || without.empty()) {
            r.verdict = "INSUFFICIENT_SAMPLE";
        } else {
            r.delta_ci = bootstrap_mean_diff_ci(full, without, seed);
            r.verdict = r.delta_ci.lo > 0 ? "ADDS_VALUE" : "NO_MEASURABLE_VALUE";
        }
        rows.push_back(r);
    }
    return rows;
}

// ---------------- baselines (identical costs/execution) ----------------
inline std::vector<SignalEvent> baseline_random(const std::vector<Candle>& b, std::uint64_t seed, double prob,
                                                double stop_frac, double rr, std::size_t max_hold) {
    std::mt19937_64 g(seed);
    std::vector<SignalEvent> ev;
    for (std::size_t i = 0; i + 1 < b.size(); ++i) {
        if (static_cast<double>(g() % 1000000ULL) / 1e6 >= prob) continue;
        const bool lng = (g() & 1ULL) != 0;
        SignalEvent e;
        e.signal_idx = i;
        e.dir = lng ? Dir::LONG : Dir::SHORT;
        const double px = b[i].c;
        e.stop_price = lng ? px * (1 - stop_frac) : px * (1 + stop_frac);
        e.target_price = lng ? px * (1 + stop_frac * rr) : px * (1 - stop_frac * rr);
        e.max_hold = max_hold;
        e.module = "BASELINE_RANDOM";
        ev.push_back(e);
    }
    return ev;
}
// SMA trend: long when close crosses above SMA(n), short when below; causal (uses bars <= i).
inline std::vector<SignalEvent> baseline_sma_trend(const std::vector<Candle>& b, std::size_t n, double stop_frac,
                                                   double rr, std::size_t max_hold) {
    std::vector<SignalEvent> ev;
    if (n < 2 || b.size() <= n + 1) return ev;
    auto sma = [&](std::size_t i) { double s = 0; for (std::size_t k = i + 1 - n; k <= i; ++k) s += b[k].c; return s / static_cast<double>(n); };
    for (std::size_t i = n; i + 1 < b.size(); ++i) {
        const bool up = b[i].c > sma(i) && b[i - 1].c <= sma(i - 1);
        const bool dn = b[i].c < sma(i) && b[i - 1].c >= sma(i - 1);
        if (!up && !dn) continue;
        SignalEvent e;
        e.signal_idx = i;
        e.dir = up ? Dir::LONG : Dir::SHORT;
        const double px = b[i].c;
        e.stop_price = up ? px * (1 - stop_frac) : px * (1 + stop_frac);
        e.target_price = up ? px * (1 + stop_frac * rr) : px * (1 - stop_frac * rr);
        e.max_hold = max_hold;
        e.module = "BASELINE_SMA_TREND";
        ev.push_back(e);
    }
    return ev;
}

// ---------------- report ----------------
inline nlohmann::json summary_json(const Summary& s) {
    nlohmann::json j;
    j["n_trades"] = s.n;
    j["win_rate"] = s.win_rate;
    j["win_rate_ci95"] = {s.win_rate_ci.lo, s.win_rate_ci.hi};
    j["profit_factor"] = s.pf_infinite ? nlohmann::json("INF") : nlohmann::json(s.profit_factor);
    j["profit_factor_ci95"] = {s.pf_ci.lo, s.pf_ci.hi};
    j["expectancy"] = s.expectancy;
    j["expectancy_ci95"] = {s.expectancy_ci.lo, s.expectancy_ci.hi};
    j["avg_win"] = s.avg_win;
    j["avg_loss"] = s.avg_loss;
    j["sharpe_per_trade"] = s.sharpe_per_trade;
    j["max_drawdown_additive"] = s.max_drawdown;
    return j;
}
inline nlohmann::json report_json(const Summary& oos, const PboResult& pbo, double dsr, std::size_t n_trials,
                                  const GateReport& g, const CostModel& cost, bool funding_applied) {
    nlohmann::json j;
    j["schema"] = "cfss.eval_report.v1";
    j["eval_version"] = kEvalVersion;
    j["oos"] = summary_json(oos);
    j["pbo"] = pbo.valid ? nlohmann::json(pbo.pbo) : nlohmann::json(nullptr);
    j["pbo_status"] = pbo.valid ? "COMPUTED" : pbo.reason;
    j["dsr_z"] = dsr;
    j["n_trials"] = n_trials;
    j["gates"] = {{"verdict", g.verdict}, {"failed", g.failed},
                  {"thresholds", {{"win_rate_gt", kGateWinRate}, {"profit_factor_gt", kGateProfitFactor},
                                  {"pbo_lt", kGatePbo}, {"dsr_z_gt", kGateDsrZ}, {"min_trades", kMinTrades}}}};
    j["costs"] = {{"commission_per_side", cost.commission_per_side}, {"slippage_per_side", cost.slippage_per_side},
                  {"basis", cost.basis}, {"funding", funding_applied ? "APPLIED" : "UNAVAILABLE"}};
    j["data_class"] = "CALLER_SUPPLIED";  // the framework cannot know provenance; the caller must label it
    return j;
}

}  // namespace cfss::eval
