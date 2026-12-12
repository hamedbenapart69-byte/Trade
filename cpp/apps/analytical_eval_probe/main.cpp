// Research probe: real-data walk-forward validation of the analytical Core + observations.
// Read-only: reads CSV files, writes one JSON report. No network, no C10, no risk gate, no Telegram.
// Usage: analytical_eval_probe <csv_dir> <out.json> [manifest.json]
// CSV columns: open_ms,open,high,low,close,volume,fund   (4h bars; fund = funding rate at that bar, else 0)
#include "cfss/analytical_context.hpp"
#include "cfss/analytical_core.hpp"
#include "cfss/analytical_observations.hpp"
#include "cfss/eval_adapter.hpp"
#include "cfss/eval_framework.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>

using namespace cfss;
namespace fs = std::filesystem;
using nlohmann::json;
namespace {

constexpr std::int64_t kInterval = 4LL * 3600 * 1000;
constexpr std::int64_t kDay = 86400LL * 1000;
constexpr std::size_t kMinSegment = 400;
constexpr std::size_t kObsStride = 100;
constexpr std::size_t kCandleWindow = 200;
const std::vector<double> kRr = {1.0, 1.5, 2.0};
const std::vector<std::size_t> kHold = {12, 24, 48};
// Walk-forward (pre-registered): anchored train, 182d test, embargo >= max hold (48 bars * 4h = 8 days)
constexpr std::int64_t kTrainMs = 730 * kDay;
constexpr std::int64_t kTestMs = 182 * kDay;
constexpr std::int64_t kEmbargoMs = 8 * kDay;

struct Series {
    std::string symbol;
    std::vector<analytical::Bar> bars;
    std::vector<double> fund, taker;
    std::vector<analytical::ctx::Features> feat;
    std::vector<eval_adapter::RawSignal> raw;
    std::size_t repaint_checked{0}, repaint_violations{0}, cp_checked{0}, cp_not_live{0};
    std::map<std::string, std::size_t> repaint_disappeared, repaint_appeared, repaint_status_evolved;
};

struct TT {  // timestamped trade
    eval::Trade t;
    std::int64_t sig_ms{0}, exit_ms{0};
    std::string symbol, family;
};

std::vector<Series> load_series(const fs::path& dir) {
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(dir)) if (e.path().extension() == ".csv") files.push_back(e.path());
    std::sort(files.begin(), files.end());
    std::vector<Series> out;
    for (const auto& f : files) {
        std::ifstream in(f);
        std::string line;
        std::getline(in, line);  // header
        std::vector<analytical::Bar> bars;
        std::vector<double> fund, taker;
        while (std::getline(in, line)) {
            std::istringstream ss(line);
            std::string tok;
            std::vector<double> v;
            while (std::getline(ss, tok, ',')) v.push_back(std::stod(tok));
            if (v.size() < 7) continue;
            const auto open_ms = static_cast<std::int64_t>(v[0]);
            bars.push_back({open_ms, open_ms + kInterval, v[1], v[2], v[3], v[4], v[5]});
            fund.push_back(v[6]);
            taker.push_back(v.size() > 7 ? v[7] : 0.0);
        }
        // split at gaps: every contiguous run >= kMinSegment is its own series
        std::size_t start = 0;
        int part = 0;
        auto flush = [&](std::size_t end) {
            if (end - start >= kMinSegment) {
                Series s;
                s.symbol = f.stem().string() + "#" + std::to_string(part++);
                s.bars.assign(bars.begin() + static_cast<std::ptrdiff_t>(start), bars.begin() + static_cast<std::ptrdiff_t>(end));
                s.fund.assign(fund.begin() + static_cast<std::ptrdiff_t>(start), fund.begin() + static_cast<std::ptrdiff_t>(end));
                s.taker.assign(taker.begin() + static_cast<std::ptrdiff_t>(start), taker.begin() + static_cast<std::ptrdiff_t>(end));
                s.feat = analytical::ctx::compute(s.bars, s.taker, s.fund);
                out.push_back(std::move(s));
            }
        };
        for (std::size_t i = 1; i < bars.size(); ++i)
            if (bars[i].open_ms - bars[i - 1].open_ms != kInterval) { flush(i); start = i; }
        flush(bars.size());
    }
    return out;
}

using Key = std::tuple<std::string, std::string, std::size_t>;  // type, direction, confirmed_idx
// Only observations whose whole structure (start_idx) lies inside [lo,hi] are comparable: the later call
// emits a shorter-history window, so older-started structures are legitimately out of its view.
std::set<Key> keys_in(const analytical::v02::Result& r, std::size_t lo, std::size_t hi) {
    std::set<Key> k;
    auto add = [&](const analytical::v02::Observation& o) {
        if (o.status == "CONFIRMED" && o.confirmed_idx && *o.confirmed_idx >= lo && *o.confirmed_idx <= hi && o.start_idx >= lo)
            k.insert({o.type, o.direction, *o.confirmed_idx});
    };
    for (const auto& o : r.price_action) add(o);
    for (const auto& o : r.chart_patterns) add(o);
    return k;
}

// Any-status presence by (type,direction,start_idx): a CONFIRMED observation that later becomes
// INVALIDATED is legitimate lifecycle evolution, not repainting; only vanishing without trace is.
std::set<std::tuple<std::string, std::string, std::size_t>> present_any(const analytical::v02::Result& r) {
    std::set<std::tuple<std::string, std::string, std::size_t>> k;
    for (const auto& o : r.price_action) k.insert({o.type, o.direction, o.start_idx});
    for (const auto& o : r.chart_patterns) k.insert({o.type, o.direction, o.start_idx});
    return k;
}

void generate_signals(Series& s) {
    analytical::Params cp;
    cp.interval_ms = kInterval;
    const auto& b = s.bars;
    // (a) Core structure events over the whole contiguous series (events are causal by construction)
    const auto full = analytical::analyze(b, b.back().available_at_ms, cp);
    if (full.data_status == "OK") {
        auto sig = eval_adapter::core_structure_signals(b, full);
        s.raw.insert(s.raw.end(), sig.begin(), sig.end());
        eval_adapter::liquidity_signals(b, full, s.raw);
    }
    // (b) observations at a stride; each call emits the last max_lookback_bars bars (120) -> contiguous coverage
    analytical::v02::Params op;
    std::optional<analytical::v02::Result> prev;
    std::size_t prev_t = 0;
    for (std::size_t t = kMinSegment / 2; t < b.size(); t += kObsStride) {
        const std::int64_t as_of = b[t].available_at_ms;
        const auto core = analytical::analyze(b, as_of, cp);
        if (core.data_status != "OK") continue;
        const auto obs = analytical::v02::analyze(b, core, as_of, op, cp);
        if (obs.data_status != "OK") continue;
        // Live-faithfulness check (geometric patterns): an observation counts only if re-running the
        // analysis exactly as of its confirmation bar reproduces it (that is what a live run would emit).
        analytical::v02::Result filtered = obs;
        filtered.chart_patterns.clear();
        for (const auto& o : obs.chart_patterns) {
            if (o.status != "CONFIRMED" || !o.confirmed_idx) { filtered.chart_patterns.push_back(o); continue; }
            ++s.cp_checked;
            const std::size_t c = *o.confirmed_idx;
            const std::int64_t as_c = b[c].available_at_ms;
            const auto core_c = analytical::analyze(b, as_c, cp);
            bool ok = false;
            if (core_c.data_status == "OK") {
                const auto obs_c = analytical::v02::analyze(b, core_c, as_c, op, cp);
                for (const auto& q : obs_c.chart_patterns)
                    if (q.type == o.type && q.direction == o.direction && q.start_idx == o.start_idx && q.confirmed_idx == o.confirmed_idx) ok = true;
            }
            if (ok) filtered.chart_patterns.push_back(o); else ++s.cp_not_live;
        }
        eval_adapter::observation_signals(b, filtered, s.raw);
        // non-repainting check on real data: what an earlier call reported for the overlap must be identical
        if (prev) {
            const std::size_t lo = t + 1 - op.max_lookback_bars, hi = prev_t;
            if (lo <= hi) {
                ++s.repaint_checked;
                const auto a = keys_in(*prev, lo, hi), b = keys_in(obs, lo, hi);
                if (a != b) {
                    const auto any_new = present_any(obs);
                    bool bad = false;
                    for (const auto& k : a) if (!b.count(k)) {
                        // find the earlier observation's start_idx to test for any-status presence
                        std::size_t st = 0;
                        bool found = false;
                        for (const auto* v : {&prev->price_action, &prev->chart_patterns})
                            for (const auto& o : *v)
                                if (o.type == std::get<0>(k) && o.direction == std::get<1>(k) && o.confirmed_idx && *o.confirmed_idx == std::get<2>(k)) { st = o.start_idx; found = true; }
                        if (found && any_new.count({std::get<0>(k), std::get<1>(k), st})) ++s.repaint_status_evolved[std::get<0>(k)];
                        else { ++s.repaint_disappeared[std::get<0>(k)]; bad = true; }
                    }
                    for (const auto& k : b) if (!a.count(k)) { ++s.repaint_appeared[std::get<0>(k)]; bad = true; }
                    if (bad) ++s.repaint_violations;
                }
            }
        }
        prev = obs;
        prev_t = t;
    }
    // (c) contextual candle patterns on a rolling window (the Core evaluates only the latest bar)
    for (std::size_t t = kCandleWindow; t < b.size(); ++t) {
        std::vector<analytical::Bar> w(b.begin() + static_cast<std::ptrdiff_t>(t + 1 - kCandleWindow), b.begin() + static_cast<std::ptrdiff_t>(t + 1));
        const auto a = analytical::analyze(w, w.back().available_at_ms, cp);
        eval_adapter::candle_signals(w, t, a, s.raw);
    }
    eval_adapter::dedupe(s.raw);
}

const std::vector<std::string> kVariants = {"", "F_RELVOL", "F_TAKER", "F_MTF", "F_REGIME", "F_FUND", "F_ALL", "F_CONF", "F_MTF_CONF"};
constexpr std::size_t kTrials = 9 * 9;  // pre-registered: 9 configs x 9 variants (incl. unfiltered) -> DSR N

// Pre-registered context filters (docs/plans/2026-12-12-context-filters-slrp-v1.md). Fail-closed on missing features.
// Distinct families agreeing in direction within the last 12 bars (causal: idx <= signal idx).
std::size_t confluence(const eval_adapter::RawSignal& r, const std::vector<eval_adapter::RawSignal>& all) {
    std::set<std::string> fams;
    for (const auto& o : all)
        if (o.dir == r.dir && o.idx <= r.idx && r.idx - o.idx <= 12) fams.insert(o.family);
    return fams.size();
}

bool pass_filter(const std::string& v, const eval_adapter::RawSignal& r, const std::vector<analytical::ctx::Features>& f,
                 const std::vector<eval_adapter::RawSignal>& all) {
    if (v.empty()) return true;
    const auto& x = f[r.idx];
    const bool lg = r.dir == eval::Dir::LONG;
    const bool relvol = x.relvol >= 1.5;
    const bool taker = x.taker_z_valid && (lg ? x.taker_z > 0 : x.taker_z < 0);
    const bool mtf = x.dtrend_valid && (lg ? x.dtrend == 1 : x.dtrend == -1);
    const bool regime = x.atr_pct >= 0.20;
    const bool fund = x.fund_valid && (lg ? x.fund_z <= 1.0 : x.fund_z >= -1.0);
    if (v == "F_RELVOL") return relvol;
    if (v == "F_TAKER") return taker;
    if (v == "F_MTF") return mtf;
    if (v == "F_REGIME") return regime;
    if (v == "F_FUND") return fund;
    if (v == "F_ALL") return mtf && relvol && regime;
    if (v == "F_CONF") return confluence(r, all) >= 2;
    if (v == "F_MTF_CONF") return mtf && confluence(r, all) >= 2;
    return false;
}

std::int64_t day_of(std::int64_t ms) { return ms / kDay; }

struct SetResult {
    std::string name;
    json report;
    std::vector<TT> oos;
};

double sharpe_of(const std::vector<TT>& v) {
    std::vector<double> r;
    for (const auto& x : v) r.push_back(x.t.net_return);
    const double sd = eval::stdev_of(r);
    return sd > 0 ? eval::mean_of(r) / sd : 0.0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) { std::cerr << "usage: analytical_eval_probe <csv_dir> <out.json> [manifest.json]\n"; return 2; }
    auto series = load_series(argv[1]);
    if (series.empty()) { std::cerr << "no series\n"; return 2; }
    std::size_t total_bars = 0;
    for (auto& s : series) { generate_signals(s); total_bars += s.bars.size(); }

    const eval::CostModel cost;
    struct Cfg { double rr; std::size_t hold; };
    std::vector<Cfg> cfgs;
    for (double rr : kRr) for (std::size_t h : kHold) cfgs.push_back({rr, h});

    // trades[c] = all timestamped trades of config c (signal families + baselines)
    std::vector<std::vector<TT>> trades(cfgs.size());
    std::map<std::string, std::size_t> rejected;
    std::int64_t t_min = INT64_MAX, t_max = 0;
    std::uint64_t seed = 1000;
    for (auto& s : series) {
        const auto candles = eval_adapter::to_candles(s.bars);
        t_min = std::min(t_min, s.bars.front().open_ms);
        t_max = std::max(t_max, s.bars.back().open_ms);
        ++seed;
        for (std::size_t c = 0; c < cfgs.size(); ++c) {
            auto push = [&](const std::vector<eval::SignalEvent>& ev, const std::map<std::string, std::string>& fam) {
                auto sim = eval::simulate_all(candles, ev, cost, &s.fund);
                rejected[s.symbol.substr(0, s.symbol.find('#'))] += sim.rejected;
                for (const auto& t : sim.trades) {
                    TT x;
                    x.t = t;
                    x.sig_ms = s.bars[t.signal_idx].available_at_ms;
                    x.exit_ms = s.bars[t.exit_idx].available_at_ms;
                    x.symbol = s.symbol;
                    auto it = fam.find(t.module);
                    x.family = it == fam.end() ? t.module : it->second;
                    trades[c].push_back(x);
                }
            };
            for (const auto& v : kVariants) {
                std::vector<eval_adapter::RawSignal> rv;
                for (const auto& r : s.raw) if (pass_filter(v, r, s.feat, s.raw)) rv.push_back(r);
                std::map<std::string, std::string> fam;
                for (const auto& r : rv) fam[r.module] = r.family + (v.empty() ? "" : "+" + v);
                push(eval_adapter::to_events(rv, s.bars, cfgs[c].rr, cfgs[c].hold), fam);
            }
            push(eval::baseline_random(candles, seed, 0.02, 0.02, cfgs[c].rr, cfgs[c].hold), {{"BASELINE_RANDOM", "BASELINE_RANDOM"}});
            push(eval::baseline_sma_trend(candles, 50, 0.02, cfgs[c].rr, cfgs[c].hold), {{"BASELINE_SMA_TREND", "BASELINE_SMA_TREND"}});
        }
    }

    // time-based anchored folds (leak checked by the independent checker)
    std::vector<eval::Fold> folds;
    for (std::int64_t tb = t_min + kTrainMs + kEmbargoMs; tb + kTestMs <= t_max; tb += kTestMs) {
        eval::Fold f;
        f.train_begin = static_cast<std::size_t>(t_min);
        f.train_end = static_cast<std::size_t>(tb - kEmbargoMs);
        f.test_begin = static_cast<std::size_t>(tb);
        f.test_end = static_cast<std::size_t>(tb + kTestMs);
        folds.push_back(f);
    }
    const bool folds_ok = eval::folds_are_leak_free(folds, static_cast<std::size_t>(t_max), static_cast<std::size_t>(kEmbargoMs));

    auto in_win = [](const TT& x, std::int64_t b, std::int64_t e) { return x.sig_ms >= b && x.sig_ms < e && x.exit_ms < e; };

    std::vector<std::pair<std::string, std::set<std::string>>> sets;
    for (const auto& v : kVariants) {
        const std::string suf = v.empty() ? "" : "+" + v;
        sets.push_back({"CORE_STRUCTURE" + suf, {"CORE_STRUCTURE" + suf}});
        sets.push_back({"CORE_CANDLE" + suf, {"CORE_CANDLE" + suf}});
        sets.push_back({"PRICE_ACTION" + suf, {"PRICE_ACTION" + suf}});
        sets.push_back({"CHART_PATTERN" + suf, {"CHART_PATTERN" + suf}});
        sets.push_back({"LIQUIDITY_POOL" + suf, {"LIQUIDITY_POOL" + suf}});
        sets.push_back({"ALL_ANALYTICAL" + suf, {"CORE_STRUCTURE" + suf, "CORE_CANDLE" + suf, "PRICE_ACTION" + suf, "CHART_PATTERN" + suf}});
    }
    sets.push_back({"BASELINE_RANDOM", {"BASELINE_RANDOM"}});
    sets.push_back({"BASELINE_SMA_TREND", {"BASELINE_SMA_TREND"}});

    json out;
    out["schema"] = "cfss.analytical_validation.v1";
    out["eval_version"] = eval::kEvalVersion;
    out["data_class"] = "REAL_ARCHIVE_BINANCE_VISION_USDM_PERP_4H";
    out["series_count"] = series.size();
    out["total_bars"] = total_bars;
    out["walk_forward"] = {{"mode", "ANCHORED"}, {"train_days_min", 730}, {"test_days", 182}, {"embargo_days", 8},
                           {"folds", folds.size()}, {"leak_free", folds_ok}};
    out["configs"] = json::array();
    for (const auto& c : cfgs) out["configs"].push_back({{"rr", c.rr}, {"max_hold_bars", c.hold}});
    out["costs"] = {{"commission_per_side", cost.commission_per_side}, {"slippage_per_side", cost.slippage_per_side},
                    {"basis", cost.basis}, {"funding", "APPLIED_REAL"}};
    out["signal_counts"] = json::object();
    std::size_t rp_chk = 0, rp_bad = 0;
    for (const auto& s : series) { rp_chk += s.repaint_checked; rp_bad += s.repaint_violations; }
    std::size_t cp_chk = 0, cp_bad = 0;
    for (const auto& s : series) { cp_chk += s.cp_checked; cp_bad += s.cp_not_live; }
    out["chart_pattern_live_replay"] = {{"confirmed_checked", cp_chk}, {"not_reproduced_as_of_confirmation_dropped", cp_bad}};
    std::map<std::string, std::size_t> r_dis, r_app, r_evo;
    for (const auto& s : series) {
        for (const auto& [k, v] : s.repaint_disappeared) r_dis[k] += v;
        for (const auto& [k, v] : s.repaint_appeared) r_app[k] += v;
        for (const auto& [k, v] : s.repaint_status_evolved) r_evo[k] += v;
    }
    out["repaint_check"] = {{"overlap_checks", rp_chk}, {"violations", rp_bad}, {"disappeared_by_type", r_dis}, {"appeared_late_by_type", r_app}, {"status_evolved_not_repaint", r_evo}};
    out["rejected_signals"] = rejected;
    out["brier_calibration"] = "NOT_APPLICABLE_NO_PROBABILITY_FORECASTS (analytical_score=null, NOT_CALIBRATED)";

    std::map<std::string, std::vector<TT>> oos_by_set;
    out["sets"] = json::object();
    for (const auto& [name, fams] : sets) {
        // trades for this set per config
        std::vector<std::vector<TT>> tc(cfgs.size());
        for (std::size_t c = 0; c < cfgs.size(); ++c)
            for (const auto& x : trades[c]) if (fams.count(x.family)) tc[c].push_back(x);
        json r;
        r["trades_per_config"] = json::array();
        for (const auto& v : tc) r["trades_per_config"].push_back(v.size());

        // walk-forward: pick config by in-sample Sharpe (n>=30), evaluate it out of sample
        std::vector<TT> oos;
        json fold_log = json::array();
        for (const auto& f : folds) {
            const auto tb = static_cast<std::int64_t>(f.train_begin), te = static_cast<std::int64_t>(f.train_end);
            int best = -1;
            double best_sh = -1e18;
            for (std::size_t c = 0; c < cfgs.size(); ++c) {
                std::vector<TT> is;
                for (const auto& x : tc[c]) if (in_win(x, tb, te)) is.push_back(x);
                if (is.size() < eval::kMinTrades) continue;
                const double sh = sharpe_of(is);
                if (sh > best_sh) { best_sh = sh; best = static_cast<int>(c); }
            }
            json fl = {{"test_begin_day", day_of(static_cast<std::int64_t>(f.test_begin))}, {"selected_config", best}};
            if (best >= 0) {
                std::size_t n = 0;
                for (const auto& x : tc[static_cast<std::size_t>(best)])
                    if (in_win(x, static_cast<std::int64_t>(f.test_begin), static_cast<std::int64_t>(f.test_end))) { oos.push_back(x); ++n; }
                fl["oos_trades"] = n;
            }
            fold_log.push_back(fl);
        }
        r["folds"] = fold_log;

        std::vector<eval::Trade> oos_t;
        for (const auto& x : oos) oos_t.push_back(x.t);
        const auto so = eval::summarize(oos_t);
        // DSR: N = configs tried; variance of per-config full-sample Sharpe
        std::vector<double> shs;
        for (const auto& v : tc) shs.push_back(sharpe_of(v));
        const double mu = eval::mean_of(shs);
        double var = 0;
        for (double x : shs) var += (x - mu) * (x - mu);
        var = shs.size() > 1 ? var / static_cast<double>(shs.size() - 1) : 0.0;
        const double dsrz = eval::dsr_z(so, name.rfind("BASELINE", 0) == 0 ? cfgs.size() : (name.rfind("LIQUIDITY", 0) == 0 ? kTrials * 5 : kTrials), var);
        // PBO: per-config daily net-return series (by exit day) over the whole timeline
        const std::int64_t d0 = day_of(t_min), d1 = day_of(t_max);
        std::vector<std::vector<double>> daily(cfgs.size(), std::vector<double>(static_cast<std::size_t>(d1 - d0 + 1), 0.0));
        for (std::size_t c = 0; c < cfgs.size(); ++c)
            for (const auto& x : tc[c]) {
                const auto d = day_of(x.exit_ms) - d0;
                if (d >= 0 && d < static_cast<std::int64_t>(daily[c].size())) daily[c][static_cast<std::size_t>(d)] += x.t.net_return;
            }
        const auto pbo = eval::pbo_cscv(daily, 16);
        const auto gate = eval::evaluate_gates(so, pbo, dsrz);
        r["oos"] = eval::summary_json(so);
        r["dsr_z"] = dsrz;
        r["pbo"] = pbo.valid ? json(pbo.pbo) : json(nullptr);
        r["pbo_status"] = pbo.valid ? "COMPUTED" : pbo.reason;
        r["gate"] = {{"verdict", gate.verdict}, {"failed", gate.failed}};
        // per-year OOS (regime proxy) and per-direction
        std::map<int, std::vector<eval::Trade>> by_year;
        std::vector<eval::Trade> longs, shorts;
        for (const auto& x : oos) {
            const int year = 1970 + static_cast<int>(x.sig_ms / (kDay * 365 + kDay / 4));
            by_year[year].push_back(x.t);
            (x.t.dir == eval::Dir::LONG ? longs : shorts).push_back(x.t);
        }
        r["oos_by_year"] = json::object();
        for (const auto& [y, v] : by_year) {
            const auto s = eval::summarize(v);
            r["oos_by_year"][std::to_string(y)] = {{"n", s.n}, {"win_rate", s.win_rate}, {"profit_factor", s.pf_infinite ? json("INF") : json(s.profit_factor)}, {"expectancy", s.expectancy}};
        }
        const auto sl = eval::summarize(longs), ss = eval::summarize(shorts);
        r["oos_by_direction"] = {{"LONG", {{"n", sl.n}, {"expectancy", sl.expectancy}, {"profit_factor", sl.profit_factor}}},
                                 {"SHORT", {{"n", ss.n}, {"expectancy", ss.expectancy}, {"profit_factor", ss.profit_factor}}}};
        out["sets"][name] = r;
        oos_by_set[name] = oos;
    }
    // Incremental value vs baselines: OOS expectancy difference with bootstrap CI
    out["vs_baseline"] = json::object();
    auto ex = [&](const std::string& n) { std::vector<double> v; for (const auto& x : oos_by_set[n]) v.push_back(x.t.net_return); return v; };
    for (const auto& base : {"BASELINE_RANDOM", "BASELINE_SMA_TREND"})
        for (const auto& n : {"CORE_STRUCTURE", "CORE_CANDLE", "PRICE_ACTION", "CHART_PATTERN", "ALL_ANALYTICAL"}) {
            const auto a = ex(n), b = ex(base);
            const auto ci = eval::bootstrap_mean_diff_ci(a, b, 99);
            out["vs_baseline"][std::string(n) + "_minus_" + base] = {
                {"delta_expectancy", eval::mean_of(a) - eval::mean_of(b)}, {"ci95", {ci.lo, ci.hi}},
                {"significant_positive", !a.empty() && !b.empty() && ci.lo > 0}};
        }
    // Pre-registered filter test: filtered minus unfiltered OOS expectancy with bootstrap CI
    out["filter_value"] = json::object();
    for (const auto& base : {"CORE_STRUCTURE", "PRICE_ACTION", "CHART_PATTERN", "LIQUIDITY_POOL", "ALL_ANALYTICAL"})
        for (const auto& v : kVariants) {
            if (v.empty()) continue;
            const auto a = ex(std::string(base) + "+" + v), b0 = ex(base);
            const auto ci = eval::bootstrap_mean_diff_ci(a, b0, 99);
            const bool adds = a.size() >= eval::kMinTrades && ci.lo > 0;
            out["filter_value"][std::string(base) + "+" + v] = {
                {"n_filtered", a.size()}, {"n_unfiltered", b0.size()},
                {"delta_expectancy", a.empty() || b0.empty() ? 0.0 : eval::mean_of(a) - eval::mean_of(b0)},
                {"ci95", {ci.lo, ci.hi}}, {"verdict", a.size() < eval::kMinTrades ? "INSUFFICIENT_SAMPLE" : (adds ? "ADDS_VALUE" : "NO_MEASURABLE_VALUE")}};
        }
    // Ablation within ALL_ANALYTICAL OOS (module level)
    std::vector<eval::Trade> all_oos;
    for (const auto& x : oos_by_set["ALL_ANALYTICAL"]) all_oos.push_back(x.t);
    out["ablation_all_analytical_oos"] = json::array();
    for (const auto& row : eval::ablate(all_oos))
        out["ablation_all_analytical_oos"].push_back({{"module", row.module}, {"n_module", row.n_module}, {"delta", row.delta},
                                                       {"ci95", {row.delta_ci.lo, row.delta_ci.hi}}, {"verdict", row.verdict}});
    // raw signal counts by module (before simulation)
    std::map<std::string, std::size_t> sc;
    for (const auto& s : series) for (const auto& r : s.raw) ++sc[r.module];
    out["signal_counts"] = sc;
    if (argc > 3) { std::ifstream m(argv[3]); if (m) out["input_manifest"] = json::parse(m, nullptr, false); }
    std::ofstream(argv[2]) << out.dump(2) << '\n';
    std::cout << "wrote " << argv[2] << " series=" << series.size() << " bars=" << total_bars << " folds=" << folds.size()
              << " leak_free=" << folds_ok << " repaint_violations=" << rp_bad << "/" << rp_chk << '\n';
    return 0;
}
