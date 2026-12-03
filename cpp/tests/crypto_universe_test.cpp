#include "cfss/okx_provider.hpp"

#include <cstdlib>
#include <iostream>
#include <set>
#include <string>

namespace {
void require(bool value, const char* message) {
    if (!value) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}
}

int main() {
    const std::string fixed_scan_material = "1h|start=100|end=200|BTC;ETH;SOL";
    const auto first_scan = cfss::okx::make_scan_id(
        fixed_scan_material, "okx-cpp-1000", "workflow-100", "1");
    const auto repeated_scan = cfss::okx::make_scan_id(
        fixed_scan_material, "okx-cpp-1000", "workflow-100", "1");
    const auto next_run_scan = cfss::okx::make_scan_id(
        fixed_scan_material, "okx-cpp-2000", "workflow-101", "1");
    const auto rerun_scan = cfss::okx::make_scan_id(
        fixed_scan_material, "okx-cpp-2000", "workflow-101", "2");
    require(first_scan == repeated_scan,
            "scan identity remains stable within the same workflow run attempt");
    require(first_scan != next_run_scan,
            "identical market window in a different workflow run receives a distinct scan identity");
    require(next_run_scan != rerun_scan,
            "a GitHub workflow rerun receives a distinct scan identity");
    bool empty_run_id_rejected = false;
    try {
        (void)cfss::okx::make_scan_id(fixed_scan_material, "");
    } catch (const std::invalid_argument&) {
        empty_run_id_rejected = true;
    }
    require(empty_run_id_rejected,
            "scan identity fails closed when the run identifier is missing");

    const std::set<std::string> verified{"BTC", "ETH", "SOL", "DOGE"};
    require(cfss::okx::valid_crypto_symbol("BTC") &&
            cfss::okx::valid_crypto_symbol("1INCH") &&
            !cfss::okx::valid_crypto_symbol("ABC.DEF") &&
            !cfss::okx::valid_crypto_symbol("ABC-DEF") &&
            !cfss::okx::valid_crypto_symbol("ABCDEFGHIJKLMNOPQRSTU"),
            "universe symbols match the exact schema-safe uppercase alphanumeric contract");
    require(cfss::okx::is_verified_crypto_underlying("BTC", verified),
            "verified crypto base symbol is admitted");
    require(cfss::okx::is_verified_crypto_underlying("eth", verified),
            "crypto symbols are case-normalized");
    require(!cfss::okx::is_verified_crypto_underlying("SOXL", {"BTC", "SOXL"}),
            "known leveraged equity ETF is excluded even if symbol collides");
    require(!cfss::okx::is_verified_crypto_underlying("NVDA", {"BTC", "NVDA"}),
            "known equity underlying is excluded");
    require(!cfss::okx::is_verified_crypto_underlying("XAU", {"BTC", "XAU"}),
            "commodity underlying is excluded");
    require(!cfss::okx::is_verified_crypto_underlying("SNDK", verified),
            "unverified symbol is excluded from the crypto universe");
    const nlohmann::json old_rows = nlohmann::json::array({
        {{"timestamp_ms", 3'600'000}, {"close", 10.0}},
        {{"timestamp_ms", 7'200'000}, {"close", 11.0}}
    });
    const nlohmann::json recent_rows = nlohmann::json::array({
        {{"timestamp_ms", 7'200'000}, {"close", 12.0}},
        {{"timestamp_ms", 10'800'000}, {"close", 13.0}}
    });
    const auto merged = cfss::okx::merge_timestamp_rows(
        old_rows, recent_rows, 3'600'000, 10'800'001, 3'600'000);
    require(merged.size() == 3U && merged.at(1).at("close") == 12.0,
            "incremental cache merge deduplicates by timestamp and prefers fresh candles");
    require(merged.front().at("timestamp_ms") == 3'600'000 &&
            merged.back().at("timestamp_ms") == 10'800'000,
            "incremental cache preserves history and appends fresh closed bars");
    const cfss::okx::Instrument btc{"BTC-USDT-SWAP", "BTC", "USDT", "USDT", 1, 1, 0.1, 1, 1, 100, 1, "BTC", "okx", "BTC-USDT-SWAP", 0.0, "USDT"};
    const cfss::okx::Instrument eth{"ETH-USDT-SWAP", "ETH", "USDT", "USDT", 1, 1, 0.1, 1, 1, 90, 1, "ETH", "okx", "ETH-USDT-SWAP", 0.0, "USDT"};
    const cfss::okx::Instrument sol{"SOL-USDT-SWAP", "SOL", "USDT", "USDT", 1, 1, 0.1, 1, 1, 1, 1, "SOL", "okx", "SOL-USDT-SWAP", 0.0, "USDT"};
    const auto pinned = cfss::okx::select_instruments(
        1, {eth, btc}, {btc, eth, sol}, {"SOL"});
    require(pinned.size() == 3U && pinned.front().base == "BTC" &&
            pinned.back().base == "SOL",
            "pending candidates remain in L1 even after falling outside top-turnover eligibility");

    const auto make_instrument = [](const std::string& base, double turnover) {
        return cfss::okx::Instrument{
            base + "-USDT-SWAP", base, "USDT", "USDT",
            1.0, 1.0, 0.1, 1.0, 1.0, turnover, 1,
            base, "okx", base + "-USDT-SWAP", 0.0, "USDT"
        };
    };
    const std::set<std::string> production_nine{
        "BTC", "ETH", "SOL", "BNB", "XRP", "DOGE", "ADA", "LINK", "AVAX"
    };
    const std::string test_manifest_sha256(64U, 'a');
    const nlohmann::json test_assets = nlohmann::json::array({
        {{"canonical_id", "cfss:asset:BTC"}, {"canonical_name", "Bitcoin"}, {"base_symbol", "BTC"}, {"symbol", "BTCUSDT"}, {"quote_symbol", "USDT"}},
        {{"canonical_id", "cfss:asset:ETH"}, {"canonical_name", "Ethereum"}, {"base_symbol", "ETH"}, {"symbol", "ETHUSDT"}, {"quote_symbol", "USDT"}},
        {{"canonical_id", "cfss:asset:SOL"}, {"canonical_name", "Solana"}, {"base_symbol", "SOL"}, {"symbol", "SOLUSDT"}, {"quote_symbol", "USDT"}},
        {{"canonical_id", "cfss:asset:BNB"}, {"canonical_name", "BNB"}, {"base_symbol", "BNB"}, {"symbol", "BNBUSDT"}, {"quote_symbol", "USDT"}},
        {{"canonical_id", "cfss:asset:XRP"}, {"canonical_name", "XRP"}, {"base_symbol", "XRP"}, {"symbol", "XRPUSDT"}, {"quote_symbol", "USDT"}},
        {{"canonical_id", "cfss:asset:DOGE"}, {"canonical_name", "Dogecoin"}, {"base_symbol", "DOGE"}, {"symbol", "DOGEUSDT"}, {"quote_symbol", "USDT"}},
        {{"canonical_id", "cfss:asset:ADA"}, {"canonical_name", "Cardano"}, {"base_symbol", "ADA"}, {"symbol", "ADAUSDT"}, {"quote_symbol", "USDT"}},
        {{"canonical_id", "cfss:asset:LINK"}, {"canonical_name", "Chainlink"}, {"base_symbol", "LINK"}, {"symbol", "LINKUSDT"}, {"quote_symbol", "USDT"}},
        {{"canonical_id", "cfss:asset:AVAX"}, {"canonical_name", "Avalanche"}, {"base_symbol", "AVAX"}, {"symbol", "AVAXUSDT"}, {"quote_symbol", "USDT"}}
    });
    const nlohmann::json test_freeze = {
        {"status", "NOT_VERIFIED"}, {"selection_timestamp_utc", nullptr},
        {"selection_rules_version", nullptr}, {"source_snapshot_hashes", nlohmann::json::array()},
        {"exclusions", nlohmann::json::array()}, {"owner_approval_reference", "OWNER_TEST"}
    };
    const auto owner_manifest = cfss::okx::load_crypto_universe(
        production_nine, test_manifest_sha256, "cfss:asset", test_assets, test_freeze);
    require(owner_manifest.symbols == production_nine &&
            owner_manifest.artifact.at("status") == "OWNER_MANIFEST_VERIFIED" &&
            owner_manifest.artifact.at("provider_id") == "owner_manifest" &&
            owner_manifest.artifact.at("source_endpoint") == "config/universe.json" &&
            owner_manifest.artifact.at("manifest_path") == "config/universe.json" &&
            owner_manifest.artifact.at("manifest_sha256") == test_manifest_sha256 &&
            owner_manifest.artifact.at("selection_freeze_status") == "NOT_VERIFIED" &&
            owner_manifest.artifact.at("symbol_count") == 9,
            "production universe is loaded and hashed from the owner manifest without a third-party coin list");
    bool invalid_manifest_rejected = false;
    try {
        (void)cfss::okx::load_crypto_universe({"BTC", "ETH"}, test_manifest_sha256, "cfss:asset", test_assets, test_freeze);
    } catch (const std::invalid_argument&) {
        invalid_manifest_rejected = true;
    }
    require(invalid_manifest_rejected,
            "incomplete owner universe manifest fails closed");
    bool invalid_manifest_hash_rejected = false;
    try {
        (void)cfss::okx::load_crypto_universe(
            production_nine, "not-a-sha256", "cfss:asset", test_assets, test_freeze);
    } catch (const std::invalid_argument&) {
        invalid_manifest_hash_rejected = true;
    }
    require(invalid_manifest_hash_rejected,
            "owner universe manifest requires a valid full-file SHA-256");
    const std::vector<cfss::okx::Instrument> nine_candidates{
        make_instrument("BTC", 100'000'000.0),
        make_instrument("ETH", 90'000'000.0),
        make_instrument("SOL", 80'000'000.0),
        make_instrument("BNB", 70'000'000.0),
        make_instrument("XRP", 60'000'000.0),
        make_instrument("DOGE", 50'000'000.0),
        make_instrument("ADA", 40'000'000.0),
        make_instrument("LINK", 30'000'000.0),
        make_instrument("AVAX", 20'000'000.0),
        make_instrument("EXTRA", 110'000'000.0)
    };
    const auto exact_nine = cfss::okx::select_production_nine_assets(
        nine_candidates, production_nine);
    const auto selected_via_discovery = cfss::okx::select_instruments(
        8, nine_candidates, nine_candidates, production_nine);
    require(selected_via_discovery.size() == 9U,
            "production discovery path enforces the manifest rather than target-count top turnover");
    require(exact_nine.size() == 9U && exact_nine.front().base == "BTC",
            "production selection emits exactly nine assets with BTC first");
    require(std::all_of(exact_nine.begin(), exact_nine.end(), [&](const auto& item) {
                return production_nine.contains(item.base);
            }),
            "wider discovery universe cannot leak into the nine-asset production selection");
    bool missing_asset_rejected = false;
    try {
        (void)cfss::okx::select_production_nine_assets(
            std::vector<cfss::okx::Instrument>(nine_candidates.begin(), nine_candidates.begin() + 8),
            production_nine);
    } catch (const std::runtime_error&) {
        missing_asset_rejected = true;
    }
    require(missing_asset_rejected,
            "missing canonical asset fails closed instead of silently shrinking production universe");
    auto low_liquidity_candidates = nine_candidates;
    low_liquidity_candidates[8] = make_instrument("AVAX", 9'999'999.0);
    const auto low_liquidity_nine = cfss::okx::select_production_nine_assets(
        low_liquidity_candidates, production_nine);
    const auto low_liquidity_avax = std::find_if(
        low_liquidity_nine.begin(), low_liquidity_nine.end(),
        [](const auto& item) { return item.base == "AVAX"; });
    require(low_liquidity_nine.size() == 9U &&
            low_liquidity_avax != low_liquidity_nine.end() &&
            !cfss::okx::passes_liquidity(low_liquidity_avax->turnover),
            "low-liquidity asset remains visible in C10 coverage while its downstream eligibility gate stays failed");

    const nlohmann::json old_cache = {
        {"schema_version", "1.0.0"},
        {"provider", {{"primary_provider_id", "okx"}}},
        {"instruments", nlohmann::json::array({
            {{"instrument_id", "BTC-USDT-SWAP"}, {"candles", nlohmann::json::array({1, 2})}},
            {{"instrument_id", "ETH-USDT-SWAP"}, {"candles", nlohmann::json::array({3, 4})}}
        })}
    };
    const nlohmann::json refreshed = nlohmann::json::array({
        {{"instrument_id", "ETH-USDT-SWAP"}, {"candles", nlohmann::json::array({5, 6})}},
        {{"instrument_id", "SOL-USDT-SWAP"}, {"candles", nlohmann::json::array({7, 8})}}
    });
    const auto checkpoint = cfss::okx::make_market_cache_snapshot(old_cache, refreshed, 1000, 2000);
    require(checkpoint.at("instruments").size() == 3U &&
            checkpoint.at("instruments").at(1).at("instrument_id") == "ETH-USDT-SWAP" &&
            checkpoint.at("instruments").at(1).at("candles").at(0) == 5 &&
            checkpoint.at("cache_entries").contains("ETH-USDT-SWAP") &&
            cfss::okx::valid_cache_entry(checkpoint.at("cache_entries"),
                checkpoint.at("instruments").at(1), "ETH-USDT-SWAP", 1000, 2000),
            "partial checkpoints preserve data and attach a verifiable provider/venue/market/timeframe/window cache key");
    auto tampered_data = checkpoint.at("instruments").at(1);
    tampered_data["candles"][0] = 999;
    require(!cfss::okx::valid_cache_entry(checkpoint.at("cache_entries"),
                tampered_data, "ETH-USDT-SWAP", 1000, 2000),
            "modified cached data is rejected by the data revision hash");
    auto tampered_metadata = checkpoint.at("cache_entries");
    tampered_metadata["ETH-USDT-SWAP"]["venue"] = "OTHER";
    require(!cfss::okx::valid_cache_entry(tampered_metadata,
                checkpoint.at("instruments").at(1), "ETH-USDT-SWAP", 1000, 2000),
            "cache entries with a mismatched venue are rejected");
    require(cfss::okx::retryable_http_failure(CURLE_OPERATION_TIMEDOUT, 0L) &&
            cfss::okx::retryable_http_failure(CURLE_OK, 429L) &&
            cfss::okx::retryable_http_failure(CURLE_OK, 503L) &&
            !cfss::okx::retryable_http_failure(CURLE_OK, 400L) &&
            !cfss::okx::retryable_http_failure(CURLE_OK, 404L),
            "provider retries are limited to transport, timeout, rate-limit and server failures");
    require(cfss::okx::retryable_okx_error_code("50011") &&
            cfss::okx::retryable_okx_error_code("50013") &&
            !cfss::okx::retryable_okx_error_code("51001"),
            "invalid instrument and parameter errors are not retried");
    require(cfss::okx::retry_delay("https://www.okx.com/api", 1) >
            cfss::okx::retry_delay("https://www.okx.com/api", 0),
            "retry backoff grows exponentially with bounded deterministic jitter");
    std::cout << "CRYPTO_UNIVERSE_TESTS_PASS\n";
    return 0;
}
