#pragma once

// V21.1 production universe manifest (config/universe.json).
// Fail-closed: exactly nine unique USDT linear-perpetual symbols, BTC first.

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace cfss::universe {

struct Manifest {
    std::string version;
    std::vector<std::string> symbols;  // e.g. BTCUSDT, in manifest order
    std::vector<std::string> bases;    // e.g. BTC, in manifest order
};

inline constexpr std::size_t kProductionAssetCount = 9U;
inline constexpr const char* kManifestEnv = "CFSS_UNIVERSE_MANIFEST";

inline Manifest parse_manifest(const nlohmann::json& doc) {
    if (!doc.is_object()) throw std::invalid_argument("universe_manifest_not_object");
    const auto version = doc.value("version", std::string{});
    if (version.empty()) throw std::invalid_argument("universe_manifest_version_missing");
    if (!doc.contains("symbols") || !doc.at("symbols").is_array())
        throw std::invalid_argument("universe_manifest_symbols_missing");
    Manifest manifest;
    manifest.version = version;
    std::set<std::string> seen;
    const std::string suffix = "USDT";
    for (const auto& value : doc.at("symbols")) {
        if (!value.is_string()) throw std::invalid_argument("universe_manifest_symbol_not_string");
        const auto symbol = value.get<std::string>();
        if (symbol.size() <= suffix.size() ||
            symbol.compare(symbol.size() - suffix.size(), suffix.size(), suffix) != 0)
            throw std::invalid_argument("universe_manifest_symbol_not_usdt");
        const bool charset_ok = std::all_of(symbol.begin(), symbol.end(), [](unsigned char c) {
            return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        });
        if (!charset_ok) throw std::invalid_argument("universe_manifest_symbol_charset_invalid");
        if (!seen.insert(symbol).second) throw std::invalid_argument("universe_manifest_symbol_duplicate");
        manifest.symbols.push_back(symbol);
        manifest.bases.push_back(symbol.substr(0U, symbol.size() - suffix.size()));
    }
    if (manifest.symbols.size() != kProductionAssetCount)
        throw std::invalid_argument("universe_manifest_must_have_exactly_nine_symbols");
    if (manifest.symbols.front() != "BTCUSDT")
        throw std::invalid_argument("universe_manifest_btc_must_be_first");
    return manifest;
}

inline Manifest load_manifest(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("universe_manifest_open_failed");
    return parse_manifest(nlohmann::json::parse(input));
}

// Restrict a discovered instrument list to the manifest, in manifest order.
// Any missing asset is a hard failure: no silent substitution by turnover rank.
template <typename Instrument>
std::vector<Instrument> restrict_to_manifest(const std::vector<Instrument>& discovered,
                                             const Manifest& manifest) {
    std::vector<Instrument> out;
    for (const auto& base : manifest.bases) {
        const auto found = std::find_if(discovered.begin(), discovered.end(),
                                        [&](const Instrument& item) { return item.base == base; });
        if (found == discovered.end())
            throw std::runtime_error("manifest_asset_missing_from_discovery:" + base);
        out.push_back(*found);
    }
    return out;
}

}  // namespace cfss::universe
