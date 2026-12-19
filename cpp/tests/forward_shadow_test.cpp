#include "cfss/forward_shadow.hpp"
#include <iostream>
using namespace cfss::forward;
static int g_fail = 0, g_total = 0;
#define CHECK(c) do { ++g_total; if (!(c)) { ++g_fail; std::cerr << "FAIL line " << __LINE__ << ": " #c "\n"; } } while (0)

static json make_l1(std::size_t hours, std::int64_t t0, unsigned seed, bool drop_one = false) {
    json candles = json::array();
    double p = 100.0;
    unsigned s = seed;
    for (std::size_t i = 0; i < hours; ++i) {
        s = s * 1664525u + 1013904223u;
        const double r = (static_cast<double>((s >> 8) & 0xFFFF) / 65535.0 - 0.5) * 2.0;
        const double o = p;
        const double target = 100.0 * (1.0 + 0.12 * std::sin(static_cast<double>(i) / 45.0) + 0.06 * std::sin(static_cast<double>(i) / 14.0));
        const double c = (o + 0.15 * (target - o)) * (1.0 + 0.004 * r);
        const double h = std::max(o, c) * 1.002, l = std::min(o, c) * 0.998;
        p = c;
        if (drop_one && i == 500) continue;
        candles.push_back({{"timestamp_ms", t0 + static_cast<std::int64_t>(i) * kHour},
                           {"open", o}, {"high", h}, {"low", l}, {"close", c}, {"volume", 10.0}, {"closed", true}});
    }
    return {{"schema_version", "1.2.0"},
            {"window", {{"timeframe", "1h"}, {"end_ms", t0 + static_cast<std::int64_t>(hours) * kHour}}},
            {"instruments", json::array({{{"instrument_id", "TEST-USDT-SWAP"}, {"unified_symbol", "TESTUSDT"}, {"timeframe", "1h"}, {"candles", candles}}})}};
}

int main() {
    const std::int64_t t0 = 1577836800000LL;  // aligned to 4h
    // aggregation
    {
        auto l1 = make_l1(16, t0, 1);
        auto bars = aggregate_4h(l1["instruments"][0]["candles"]);
        CHECK(bars.size() == 4);
        CHECK(bars[0].open_ms == t0 && bars[0].available_at_ms == t0 + k4h);
        CHECK(bars[0].h >= bars[0].l);
        auto gap = make_l1(16, t0, 1, false);
        gap["instruments"][0]["candles"].erase(5);  // remove one 1h bar -> that 4h bar is dropped
        CHECK(aggregate_4h(gap["instruments"][0]["candles"]).size() == 3);
        auto open_bar = make_l1(16, t0, 1);
        open_bar["instruments"][0]["candles"][15]["closed"] = false;
        CHECK(aggregate_4h(open_bar["instruments"][0]["candles"]).size() == 3);
    }
    // schema guards
    {
        bool threw = false;
        try { process(json::object(), empty_ledger()); } catch (...) { threw = true; }
        CHECK(threw);
        threw = false;
        try { process(make_l1(100, t0, 1), json::object()); } catch (...) { threw = true; }
        CHECK(threw);
    }
    // insufficient history: start fixed, no signals
    {
        auto out = process(make_l1(100, t0, 1), empty_ledger());
        CHECK(out["signals"].empty());
        CHECK(out["start_ms"].get<std::int64_t>() == t0 + 100 * kHour);
        CHECK(out["actionable"] == false);
    }
    // history is NOT backfilled: first run with real history records zero signals
    {
        auto out = process(make_l1(6000, t0, 7), empty_ledger());
        CHECK(out["signals"].empty());
    }
    // Sequential live-like runs (one per new 4h bar). start_ms forced to the past so signals count.
    {
        const std::size_t total_h = 6400;
        auto cut = [&](std::size_t hours) { return make_l1(hours, t0, 7); };  // same seed => prefix identical to history
        auto run_all = [&](std::size_t from_h) {
            auto led = empty_ledger();
            led["start_ms"] = 1;
            for (std::size_t h = from_h; h <= total_h; h += 4) led = process(cut(h), led, "PRICE_ACTION");
            return led;
        };
        const auto a = run_all(5800);
        CHECK(run_all(6300) == run_all(6300));           // deterministic
        CHECK(a["signals"].size() >= 3);                 // non-vacuous: the wavy series produces chart patterns
        std::size_t closed_total = 0;
        bool statuses_ok = true, fresh_ok = true;
        for (const auto& s : a["signals"]) {
            CHECK(s["first_seen_ms"].get<std::int64_t>() == s["signal_close_ms"].get<std::int64_t>());  // recorded on the confirming bar
            for (const auto& kv : s["outcomes"].items()) {
                const std::string st = kv.value()["status"];
                if (st == "CLOSED") ++closed_total;
                if (st != "OPEN" && st != "CLOSED" && st != "REJECTED") statuses_ok = false;
            }
        }
        CHECK(closed_total > 0);
        CHECK(statuses_ok && fresh_ok);
        CHECK(a["summary"]["configs"].size() == 9);
        // Missed-run rule: a pattern first seen two bars after its confirmation is never recorded.
        // start_ms rule: a pattern confirmed before start_ms is never recorded; at/after start_ms it is.
        if (!a["signals"].empty()) {
            const auto& s0 = a["signals"][0];
            const auto close_ms = s0["signal_close_ms"].get<std::int64_t>();
            const auto h_at = static_cast<std::size_t>((close_ms - t0) / kHour);
            auto led1 = empty_ledger();
            led1["start_ms"] = 1;
            auto late = process(cut(h_at + 8), led1, "PRICE_ACTION");
            bool found_late = false;
            for (const auto& t : late["signals"]) if (t["key"] == s0["key"]) found_late = true;
            CHECK(!found_late);
            auto before = empty_ledger();
            before["start_ms"] = close_ms + 1;
            bool found_before = false;
            const auto rb = process(cut(h_at), before, "PRICE_ACTION");
            for (const auto& t : rb["signals"]) if (t["key"] == s0["key"]) found_before = true;
            CHECK(!found_before);
            auto exact = empty_ledger();
            exact["start_ms"] = close_ms;
            bool found_exact = false;
            const auto rx = process(cut(h_at), exact, "PRICE_ACTION");
            for (const auto& t : rx["signals"]) if (t["key"] == s0["key"]) found_exact = true;
            CHECK(found_exact);
        }
        // idempotent: re-processing the final state adds nothing
        auto again = process(cut(total_h), a, "PRICE_ACTION");
        CHECK(again["signals"].size() == a["signals"].size());
        // a run that starts later (prefix of the same history) never changes already-closed outcomes
        const auto early = [&] {
            auto led = empty_ledger();
            led["start_ms"] = 1;
            for (std::size_t h = 5800; h <= 6100; h += 4) led = process(cut(h), led, "PRICE_ACTION");
            return led;
        }();
        std::size_t matched = 0, same = 0;
        for (const auto& s : early["signals"])
            for (const auto& t : a["signals"]) {
                if (t["key"] != s["key"]) continue;
                ++matched;
                bool ok = true;
                for (const auto& kv : s["outcomes"].items())
                    if (kv.value()["status"] == "CLOSED" && t["outcomes"][kv.key()] != kv.value()) ok = false;
                if (ok) ++same;
            }
        CHECK(matched == early["signals"].size());
        CHECK(same == matched);
    }
    std::cout << "forward_shadow_tests checks=" << g_total << " failures=" << g_fail << '\n';
    return g_fail == 0 ? 0 : 1;
}
