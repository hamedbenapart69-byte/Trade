// Analytical Context v0.3 — causal per-bar market-context features.
//
// Mathematical definitions (all features at bar i use bars 0..i ONLY; nothing is revised later):
//   atr14[i]      = mean(TR[i-13..i]),  TR = max(h-l, |h-c_prev|, |l-c_prev|)
//   atr_pct[i]    = rank of atr14[i]/c[i] among the last 250 such values (incl. itself), in [0,1]   (volatility regime)
//   er20[i]       = |c[i]-c[i-20]| / sum_{k=i-19..i}|c[k]-c[k-1]|                                     (trend efficiency, Kaufman)
//   relvol[i]     = v[i] / median(v[i-50..i-1])                                                         (participation)
//   taker[i]      = taker_buy_base[i] / v[i]  (aggressive-buy share; 0.5 = balanced)
//   taker_z[i]    = (taker[i]-mean)/sd over the prior 50 bars
//   fund_z[i]     = z-score of the latest non-zero funding print vs non-zero prints of the prior 270 bars (crowding)
//   dtrend[i]     = +1/-1/0 from COMPLETED UTC days strictly before bar i's day: close>SMA20 and SMA20 rising vs 5 days ago (MTF)
// Hypotheses and falsification are pre-registered in docs/plans/2026-12-12-context-filters-slrp-v1.md.
// Outputs are NOT_CALIBRATED context features: never actionable, never an order, never a score.
#pragma once

#include "cfss/analytical_core.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace cfss::analytical::ctx {

inline constexpr const char* kVersion = "analytical_context_v0.3";

struct Features {
    double atr14{0.0};
    double atr_pct{-1.0};   // -1 = not enough history
    double er20{-1.0};
    double relvol{-1.0};
    double taker{-1.0};
    double taker_z{0.0};
    bool taker_z_valid{false};
    double fund_z{0.0};
    bool fund_valid{false};
    int dtrend{0};
    bool dtrend_valid{false};
};

struct Params {
    std::size_t atr_period{14};
    std::size_t pct_window{250};
    std::size_t er_period{20};
    std::size_t vol_window{50};
    std::size_t taker_window{50};
    std::size_t fund_window{270};
    std::size_t daily_sma{20};
    std::size_t daily_slope_lag{5};
    std::int64_t day_ms{86400000LL};
};

inline double median_of(std::vector<double> v) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    const std::size_t n = v.size();
    return n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

// bars: contiguous series. taker/fund: parallel vectors (may be empty = feature unavailable).
inline std::vector<Features> compute(const std::vector<Bar>& b, const std::vector<double>& taker_base,
                                     const std::vector<double>& fund, const Params& p = {}) {
    const std::size_t n = b.size();
    std::vector<Features> f(n);
    std::vector<double> tr(n, 0.0), atr(n, 0.0), natr(n, 0.0);
    for (std::size_t i = 1; i < n; ++i)
        tr[i] = std::max({b[i].h - b[i].l, std::abs(b[i].h - b[i - 1].c), std::abs(b[i].l - b[i - 1].c)});
    for (std::size_t i = p.atr_period; i < n; ++i) {
        double s = 0;
        for (std::size_t k = i + 1 - p.atr_period; k <= i; ++k) s += tr[k];
        atr[i] = s / static_cast<double>(p.atr_period);
        natr[i] = b[i].c > 0 ? atr[i] / b[i].c : 0.0;
        f[i].atr14 = atr[i];
    }
    for (std::size_t i = 0; i < n; ++i) {
        // volatility percentile
        if (i >= p.atr_period + p.pct_window - 1) {
            std::size_t le = 0;
            for (std::size_t k = i + 1 - p.pct_window; k <= i; ++k) if (natr[k] <= natr[i]) ++le;
            f[i].atr_pct = static_cast<double>(le) / static_cast<double>(p.pct_window);
        }
        // efficiency ratio
        if (i >= p.er_period) {
            double path = 0;
            for (std::size_t k = i + 1 - p.er_period; k <= i; ++k) path += std::abs(b[k].c - b[k - 1].c);
            f[i].er20 = path > 0 ? std::abs(b[i].c - b[i - p.er_period].c) / path : 0.0;
        }
        // relative volume vs prior median
        if (i >= p.vol_window) {
            std::vector<double> w;
            for (std::size_t k = i - p.vol_window; k < i; ++k) w.push_back(b[k].v);
            const double m = median_of(w);
            f[i].relvol = m > 0 ? b[i].v / m : -1.0;
        }
        // taker imbalance
        if (taker_base.size() == n && b[i].v > 0) {
            f[i].taker = taker_base[i] / b[i].v;
            if (i >= p.taker_window) {
                double mu = 0, cnt = 0;
                for (std::size_t k = i - p.taker_window; k < i; ++k)
                    if (b[k].v > 0) { mu += taker_base[k] / b[k].v; cnt += 1; }
                if (cnt > 10) {
                    mu /= cnt;
                    double var = 0;
                    for (std::size_t k = i - p.taker_window; k < i; ++k)
                        if (b[k].v > 0) { const double d = taker_base[k] / b[k].v - mu; var += d * d; }
                    const double sd = std::sqrt(var / cnt);
                    if (sd > 0) { f[i].taker_z = (f[i].taker - mu) / sd; f[i].taker_z_valid = true; }
                }
            }
        }
        // funding crowding z (non-zero prints only)
        if (fund.size() == n && i >= p.fund_window) {
            double last = 0;
            bool have = false;
            std::vector<double> prints;
            for (std::size_t k = i + 1 - p.fund_window; k <= i; ++k)
                if (fund[k] != 0.0) { prints.push_back(fund[k]); last = fund[k]; have = true; }
            if (have && prints.size() >= 30) {
                double mu = 0;
                for (double x : prints) mu += x;
                mu /= static_cast<double>(prints.size());
                double var = 0;
                for (double x : prints) var += (x - mu) * (x - mu);
                const double sd = std::sqrt(var / static_cast<double>(prints.size()));
                if (sd > 0) { f[i].fund_z = (last - mu) / sd; f[i].fund_valid = true; }
            }
        }
    }
    // MTF: completed UTC days strictly before the current bar's day
    std::vector<double> dclose;       // close of each completed day, chronological
    std::vector<std::int64_t> dkey;   // day index
    std::size_t day_start = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const std::int64_t d = b[i].open_ms / p.day_ms;
        if (i > 0 && d != b[i - 1].open_ms / p.day_ms) {  // previous day just completed (bars day_start..i-1)
            dclose.push_back(b[i - 1].c);
            dkey.push_back(b[i - 1].open_ms / p.day_ms);
            day_start = i;
        }
        (void)day_start;
        const std::size_t m = dclose.size();
        if (m >= p.daily_sma + p.daily_slope_lag) {
            auto sma = [&](std::size_t end) {  // mean of dclose[end-sma+1..end]
                double s = 0;
                for (std::size_t k = end + 1 - p.daily_sma; k <= end; ++k) s += dclose[k];
                return s / static_cast<double>(p.daily_sma);
            };
            const double now = sma(m - 1), before = sma(m - 1 - p.daily_slope_lag);
            f[i].dtrend_valid = true;
            f[i].dtrend = (dclose[m - 1] > now && now > before) ? 1 : (dclose[m - 1] < now && now < before ? -1 : 0);
        }
    }
    return f;
}


struct CheckedResult {
    std::string status{"INVALID"};
    std::string error;
    std::vector<Features> features;
};

// Fail-closed boundary for untrusted provider data. The legacy compute() remains
// available for already-validated research fixtures; production callers should
// use compute_checked() so malformed inputs cannot silently become features.
inline bool valid_params(const Params& p) {
    return p.atr_period >= 1 && p.atr_period <= 1000 &&
           p.pct_window >= 2 && p.pct_window <= 5000 &&
           p.er_period >= 1 && p.er_period <= 1000 &&
           p.vol_window >= 1 && p.vol_window <= 5000 &&
           p.taker_window >= 2 && p.taker_window <= 5000 &&
           p.fund_window >= 2 && p.fund_window <= 10000 &&
           p.daily_sma >= 2 && p.daily_sma <= 1000 &&
           p.daily_slope_lag >= 1 && p.daily_slope_lag <= 1000 &&
           p.day_ms > 0;
}

inline CheckedResult compute_checked(const std::vector<Bar>& bars,
                                     const std::vector<double>& taker_base,
                                     const std::vector<double>& funding,
                                     const Params& p = {}) {
    CheckedResult out;
    if (!valid_params(p)) {
        out.error = "INVALID_CONTEXT_PARAMETERS";
        return out;
    }
    if ((!taker_base.empty() && taker_base.size() != bars.size()) ||
        (!funding.empty() && funding.size() != bars.size())) {
        out.error = "SIDE_DATA_LENGTH_MISMATCH";
        return out;
    }
    for (std::size_t i = 0; i < bars.size(); ++i) {
        const auto& b = bars[i];
        if (!finite_bar(b)) {
            out.error = "INVALID_OHLCV_BAR";
            return out;
        }
        if (i > 0 && (b.open_ms <= bars[i - 1].open_ms ||
                      b.available_at_ms <= bars[i - 1].available_at_ms)) {
            out.error = "UNORDERED_OR_DUPLICATE_BAR";
            return out;
        }
        if (!taker_base.empty() &&
            (!std::isfinite(taker_base[i]) || taker_base[i] < 0.0 ||
             taker_base[i] > b.v)) {
            out.error = "INVALID_TAKER_BUY_BASE";
            return out;
        }
        if (!funding.empty() && !std::isfinite(funding[i])) {
            out.error = "NON_FINITE_FUNDING";
            return out;
        }
    }
    out.features = compute(bars, taker_base, funding, p);
    out.status = bars.empty() ? "INSUFFICIENT" : "OK";
    if (bars.empty()) out.error = "NO_OHLCV_BARS";
    return out;
}

}  // namespace cfss::analytical::ctx
