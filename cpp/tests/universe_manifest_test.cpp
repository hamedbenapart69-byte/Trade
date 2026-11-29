#include "cfss/universe_manifest.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <algorithm>
#include <vector>

namespace {
void require(bool value, const char* message) {
    if (!value) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}
template <typename F>
bool throws(F&& f) {
    try { f(); } catch (const std::exception&) { return true; }
    return false;
}
struct Inst { std::string base; std::string id; };
}  // namespace

int main(int argc, char** argv) {
    using nlohmann::json;
    namespace u = cfss::universe;

    // Real production manifest (path passed by CTest), if provided.
    if (argc > 1) {
        const auto real = u::load_manifest(argv[1]);
        require(real.symbols.size() == 9U && real.symbols.front() == "BTCUSDT" &&
                real.bases.front() == "BTC" && !real.version.empty(),
                "config/universe.json is a valid nine-asset V21.1 manifest");
    }

    const json good = {
        {"version", "T"},
        {"symbols", {"BTCUSDT","ETHUSDT","SOLUSDT","BNBUSDT","XRPUSDT","DOGEUSDT","ADAUSDT","LINKUSDT","AVAXUSDT"}}};
    const auto m = u::parse_manifest(good);
    require(m.bases.size() == 9U && m.bases[1] == "ETH", "valid manifest parses with bases");

    auto mutate = [&](auto&& fn) { json j = good; fn(j); return j; };
    require(throws([&] { u::parse_manifest(mutate([](json& j) { j["symbols"].erase(j["symbols"].begin() + 8); })); }),
            "eight symbols rejected");
    require(throws([&] { u::parse_manifest(mutate([](json& j) { j["symbols"].push_back("DOTUSDT"); })); }),
            "ten symbols rejected");
    require(throws([&] { u::parse_manifest(mutate([](json& j) { j["symbols"][8] = "ETHUSDT"; })); }),
            "duplicate symbol rejected");
    require(throws([&] { u::parse_manifest(mutate([](json& j) { std::swap(j["symbols"][0], j["symbols"][1]); })); }),
            "BTC not first rejected");
    require(throws([&] { u::parse_manifest(mutate([](json& j) { j["symbols"][8] = "AVAXUSD"; })); }),
            "non-USDT symbol rejected");
    require(throws([&] { u::parse_manifest(mutate([](json& j) { j["symbols"][8] = "avaxUSDT"; })); }),
            "lowercase symbol rejected");
    require(throws([&] { u::parse_manifest(mutate([](json& j) { j.erase("version"); })); }),
            "missing version rejected");
    require(throws([&] { u::parse_manifest(json::array()); }), "non-object rejected");

    // restrict_to_manifest: manifest order, no turnover-rank substitution, fail-closed on missing.
    std::vector<Inst> discovered;
    for (const auto* b : {"DOT","ETH","BTC","AVAX","LINK","ADA","DOGE","XRP","BNB","SOL","PEPE"})
        discovered.push_back({b, std::string(b) + "-USDT-SWAP"});
    const auto pinned = u::restrict_to_manifest(discovered, m);
    require(pinned.size() == 9U && pinned.front().base == "BTC" && pinned[1].base == "ETH" &&
            pinned.back().base == "AVAX", "restriction keeps exactly the nine in manifest order");
    discovered.erase(std::remove_if(discovered.begin(), discovered.end(),
                     [](const Inst& i) { return i.base == "LINK"; }), discovered.end());
    require(throws([&] { u::restrict_to_manifest(discovered, m); }),
            "missing manifest asset fails closed instead of substituting another symbol");
    return 0;
}
