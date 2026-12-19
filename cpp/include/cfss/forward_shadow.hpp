#pragma once
// Forward (unseen-data) shadow ledger for the CHART_PATTERN hypothesis.
// Research/observation only: never produces an actionable signal and never sends an order.
// Pre-registered: all 9 (rr, hold) configurations are tracked per signal; no configuration is
// selected on forward data. Only signals whose confirming 4h bar closed at/after ledger start_ms
// count as forward evidence (start_ms is fixed on the first run, so nothing historical is backfilled).
#include "cfss/analytical_core.hpp"
#include "cfss/analytical_observations.hpp"
#include "cfss/eval_adapter.hpp"
#include "cfss/eval_framework.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace cfss::forward {

using json = nlohmann::json;

inline constexpr std::int64_t kHour = 3'600'000LL;
inline constexpr std::int64_t k4h = 4 * kHour;
inline constexpr const char* kSchema = "cfss_forward_shadow_ledger_v1";

struct Config { double rr; std::size_t hold; };
inline const std::vector<Config>& configs() {
    static const std::vector<Config> c = {
        {1.0, 12}, {1.0, 24}, {1.0, 48}, {1.5, 12}, {1.5, 24}, {1.5, 48}, {2.0, 12}, {2.0, 24}, {2.0, 48}};
    return c;
}

// Aggregate closed 1h candles into UTC-aligned 4h bars; a 4h bar needs all four closed 1h bars.
inline std::vector<analytical::Bar> aggregate_4h(const json& candles) {
    std::map<std::int64_t, json> by_ts;
    for (const auto& c : candles) {
        if (!c.is_object() || !c.value("closed", false)) continue;
        const auto ts = c.value("timestamp_ms", std::int64_t{0});
        if (ts <= 0 || ts % kHour != 0) continue;
        by_ts[ts] = c;
    }
    std::vector<analytical::Bar> out;
    std::set<std::int64_t> starts;
    for (const auto& kv : by_ts) starts.insert(kv.first - kv.first % k4h);
    for (const auto start : starts) {
        analytical::Bar b{};
        b.open_ms = start;
        b.available_at_ms = start + k4h;
        bool ok = true;
        for (int i = 0; i < 4 && ok; ++i) {
            const auto it = by_ts.find(start + i * kHour);
            if (it == by_ts.end()) { ok = false; break; }
            const auto& c = it->second;
            if (!c.contains("open") || !c.contains("high") || !c.contains("low") ||
                !c.contains("close") || !c.contains("volume") || !c["open"].is_number() ||
                !c["high"].is_number() || !c["low"].is_number() || !c["close"].is_number() ||
                !c["volume"].is_number()) { ok = false; break; }
            const double o = c["open"], h = c["high"], l = c["low"], cl = c["close"], v = c["volume"];
            if (!(o > 0 && h > 0 && l > 0 && cl > 0) || h < l) { ok = false; break; }
            if (i == 0) { b.o = o; b.h = h; b.l = l; }
            b.h = std::max(b.h, h);
            b.l = std::min(b.l, l);
            if (i == 3) b.c = cl;
            b.v += v;
        }
        if (ok) out.push_back(b);
    }
    return out;
}

inline json empty_ledger() {
    return {{"schema", kSchema}, {"start_ms", 0}, {"label", "PROXY_FORWARD_SHADOW"},
            {"cost_basis", "COMMISSION_0.04PCT_SLIPPAGE_0.02PCT_PER_SIDE_FUNDING_UNAVAILABLE"},
            {"actionable", false}, {"signals", json::array()}};
}

inline std::string signal_key(const std::string& symbol, const std::string& type, const std::string& dir,
                              std::int64_t open_ms) {
    return symbol + "|" + type + "|" + dir + "|" + std::to_string(open_ms);
}

inline json summarize(const json& ledger) {
    json cfgs = json::array();
    for (std::size_t k = 0; k < configs().size(); ++k) {
        std::size_t closed = 0, wins = 0;
        double gp = 0, gl = 0, sum = 0;
        for (const auto& s : ledger.at("signals")) {
            const auto& o = s.at("outcomes").at(std::to_string(k));
            if (o.value("status", "") != "CLOSED") continue;
            const double r = o.value("net_return", 0.0);
            ++closed; sum += r;
            if (r > 0) { ++wins; gp += r; } else gl += -r;
        }
        cfgs.push_back({{"config", k}, {"rr", configs()[k].rr}, {"hold_bars", configs()[k].hold},
                        {"closed", closed}, {"wins", wins},
                        {"win_rate", closed ? json(double(wins) / double(closed)) : json(nullptr)},
                        {"profit_factor", (closed && gl > 0) ? json(gp / gl) : json(nullptr)},
                        {"mean_net_return", closed ? json(sum / double(closed)) : json(nullptr)}});
    }
    return {{"signals_total", ledger.at("signals").size()}, {"configs", cfgs},
            {"gate_note", "forward evidence is informational; V21 gates (WR>0.50, PF>1.40, PBO<0.40, DSR_Z>1.00) "
                          "are evaluated only once the pre-registered minimum sample is reached"}};
}

// Update the ledger from an L1 artifact (instruments[].candles, timeframe 1h).
inline json process(const json& l1, json ledger, const std::string& family = "CHART_PATTERN") {
    if (l1.value("schema_version", std::string{}) != "1.2.0" || !l1.contains("instruments") ||
        !l1.at("instruments").is_array())
        throw std::runtime_error("forward_l1_schema_invalid");
    if (!ledger.is_object() || ledger.value("schema", std::string{}) != kSchema)
        throw std::runtime_error("forward_ledger_schema_invalid");
    const auto end_ms = l1.value("window", json::object()).value("end_ms", std::int64_t{0});
    if (end_ms <= 0) throw std::runtime_error("forward_l1_end_missing");
    if (ledger.value("start_ms", std::int64_t{0}) == 0) ledger["start_ms"] = end_ms;
    const auto start_ms = ledger.at("start_ms").get<std::int64_t>();

    std::set<std::string> known;
    for (const auto& s : ledger.at("signals")) known.insert(s.value("key", std::string{}));

    for (const auto& inst : l1.at("instruments")) {
        if (inst.value("timeframe", std::string{}) != "1h" || !inst.contains("candles")) continue;
        const std::string symbol = inst.value("unified_symbol", std::string{});
        if (symbol.empty()) continue;
        const auto bars = aggregate_4h(inst.at("candles"));
        if (bars.size() < 200) continue;  // insufficient history: no analysis
        // Detect gaps: any non-contiguous 4h step makes the series untrustworthy; use the last contiguous run.
        std::size_t first = 0;
        for (std::size_t i = 1; i < bars.size(); ++i)
            if (bars[i].open_ms - bars[i - 1].open_ms != k4h) first = i;
        std::vector<analytical::Bar> b(bars.begin() + static_cast<std::ptrdiff_t>(first), bars.end());
        if (b.size() < 200) continue;
        const auto as_of = b.back().available_at_ms;
        analytical::Params cp;
        cp.interval_ms = k4h;
        const auto core = analytical::analyze(b, as_of, cp);
        if (core.data_status != "OK") continue;
        const auto obs = analytical::v02::analyze(b, core, as_of, analytical::v02::Params{}, cp);
        if (obs.data_status != "OK") continue;
        std::vector<eval_adapter::RawSignal> raw;
        eval_adapter::observation_signals(b, obs, raw);
        for (const auto& r : raw) {
            if (r.family != family) continue;
            if (b[r.idx].available_at_ms < start_ms) continue;  // not forward evidence
            // Live-faithful: only a pattern confirmed on the newest closed bar is recordable. A pattern first
            // seen later (missed run) could not have been acted on at its next open, so it is never recorded.
            if (r.idx + 1 != b.size()) continue;
            const std::string dir = r.dir == eval::Dir::LONG ? "LONG" : "SHORT";
            const auto key = signal_key(symbol, r.module, dir, b[r.idx].open_ms);
            if (!known.insert(key).second) continue;
            json outs = json::object();
            for (std::size_t k = 0; k < configs().size(); ++k) outs[std::to_string(k)] = {{"status", "OPEN"}};
            ledger["signals"].push_back({{"key", key}, {"symbol", symbol}, {"type", r.module}, {"direction", dir},
                                         {"signal_open_ms", b[r.idx].open_ms},
                                         {"signal_close_ms", b[r.idx].available_at_ms},
                                         {"stop", r.stop}, {"first_seen_ms", end_ms}, {"outcomes", outs}});
        }
        // Resolve open outcomes for this symbol.
        const auto candles = eval_adapter::to_candles(b);
        const eval::CostModel cost{};
        for (auto& s : ledger["signals"]) {
            if (s.value("symbol", std::string{}) != symbol) continue;
            std::size_t idx = b.size();
            for (std::size_t i = 0; i < b.size(); ++i)
                if (b[i].open_ms == s.at("signal_open_ms").get<std::int64_t>()) { idx = i; break; }
            if (idx >= b.size()) continue;
            const auto dir = s.at("direction").get<std::string>() == "LONG" ? eval::Dir::LONG : eval::Dir::SHORT;
            for (std::size_t k = 0; k < configs().size(); ++k) {
                auto& o = s["outcomes"][std::to_string(k)];
                if (o.value("status", std::string{}) != "OPEN") continue;
                eval::SignalEvent e;
                e.signal_idx = idx;
                e.dir = dir;
                e.stop_price = s.at("stop").get<double>();
                const double px = b[idx].c;
                const double sgn = dir == eval::Dir::LONG ? 1.0 : -1.0;
                e.target_price = px + sgn * configs()[k].rr * std::fabs(px - e.stop_price);
                e.max_hold = configs()[k].hold;
                e.module = s.at("type").get<std::string>();
                const auto t = eval::simulate_trade(candles, e, cost);
                if (t) {
                    o = {{"status", "CLOSED"}, {"net_return", t->net_return}, {"r_multiple", t->r_multiple},
                         {"exit_reason", t->exit_reason}, {"exit_open_ms", b[t->exit_idx].open_ms}};
                } else if (idx + 1 < b.size() && idx + configs()[k].hold < b.size()) {
                    o = {{"status", "REJECTED"}};  // enough data but the trade was invalid (e.g. stop on wrong side)
                }
            }
        }
    }
    ledger["updated_ms"] = end_ms;
    ledger["summary"] = summarize(ledger);
    return ledger;
}

}  // namespace cfss::forward
