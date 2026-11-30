#include "cfss/http_utils.hpp"
#include "cfss/hash.hpp"
#include "cfss/atomic_file.hpp"
#include "cfss/l1_contract.hpp"
#include "cfss/okx_provider.hpp"
#include "cfss/signal.hpp"
#include "cfss/telegram_l3.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <string>

#ifndef CFSS_REPO_ROOT
#define CFSS_REPO_ROOT "."
#endif

namespace {
void add_market_reference_fixture(nlohmann::json& contract) {
    const std::array<std::string, 9> bases{"BTC","ETH","SOL","BNB","XRP","DOGE","ADA","LINK","AVAX"};
    nlohmann::json cp = nlohmann::json::array();
    nlohmann::json okx = nlohmann::json::array();
    nlohmann::json dl = nlohmann::json::array();
    nlohmann::json cr = nlohmann::json::array();
    nlohmann::json cmp = nlohmann::json::array();
    nlohmann::json mwc = nlohmann::json::array();
    for (const auto& base : bases) {
        const auto id = "cfss:asset:" + base;
        const auto symbol = base + "USDT";
        cp.push_back({
            {"canonical_id",id},{"symbol",symbol},{"provider_id","coinpaprika"},
            {"provider_asset_id",nullptr},{"source_timestamp",nullptr},{"source_timestamp_ms",nullptr},
            {"retrieved_at_ms",1LL},{"source_age_ms",nullptr},{"price_usd",nullptr},
            {"spot_volume_24h_usd",nullptr},{"market_cap_usd",nullptr},
            {"freshness_status","UNAVAILABLE"},{"data_quality","UNAVAILABLE"},{"mapping_status","NOT_TESTED"}});
        okx.push_back({
            {"canonical_id",id},{"symbol",symbol},{"provider_id","okx_index"},
            {"provider_asset_id",base + "-USDT"},{"source_timestamp_ms",nullptr},
            {"retrieved_at_ms",1LL},{"source_age_ms",nullptr},{"price_usd",nullptr},
            {"freshness_status","UNAVAILABLE"},{"data_quality","UNAVAILABLE"}});
        dl.push_back({
            {"canonical_id",id},{"symbol",symbol},{"provider_id","defillama_price_oracle"},
            {"provider_asset_id",nullptr},{"source_timestamp_ms",nullptr},{"retrieved_at_ms",1LL},
            {"source_age_ms",nullptr},{"price_usd",nullptr},{"confidence",nullptr},
            {"freshness_status","UNAVAILABLE"},{"data_quality","UNAVAILABLE"},{"mapping_status","NOT_TESTED"}});
        const auto* cr_mapping = cfss::coinranking::mapping_for({
            {"canonical_id",id},{"base_symbol",base}});
        cr.push_back({
            {"canonical_id",id},{"symbol",symbol},{"provider_id","coinranking_market_aggregator"},
            {"coinmarketcap_id",cr_mapping ? nlohmann::json(cr_mapping->coinmarketcap_id) : nlohmann::json(nullptr)},
            {"provider_asset_id",nullptr},{"source_timestamp_ms",nullptr},{"retrieved_at_ms",1LL},
            {"source_age_ms",nullptr},{"price_usd",nullptr},{"market_count",nullptr},{"exchange_count",nullptr},
            {"low_volume",nullptr},{"confidence_status","NOT_PROVIDED"},{"freshness_status","UNAVAILABLE"},
            {"data_quality","UNAVAILABLE"},{"mapping_status","NOT_TESTED"},{"http_status",nullptr},
            {"error_code","MISSING_API_KEY"}});
        cmp.push_back({
            {"canonical_id",id},{"symbol",symbol},{"coinpaprika_price_usd",nullptr},
            {"okx_index_price_usd",nullptr},{"price_deviation_pct",nullptr},{"deviation_status","NOT_CALIBRATED"}});
        mwc.push_back({
            {"canonical_id",id},{"symbol",symbol},{"coinpaprika_price_usd",nullptr},
            {"defillama_price_usd",nullptr},{"coinpaprika_age_ms",nullptr},{"defillama_age_ms",nullptr},
            {"coinranking_price_usd",nullptr},{"coinranking_age_ms",nullptr},
            {"price_deviation_pct",nullptr},{"comparison_status","UNAVAILABLE"},{"deviation_status","NOT_CALIBRATED"}});
    }

    nlohmann::json symbols = nlohmann::json::array();
    nlohmann::json assets = nlohmann::json::array();
    const std::map<std::string, std::string> names{
        {"BTC","Bitcoin"},{"ETH","Ethereum"},{"SOL","Solana"},{"BNB","BNB"},
        {"XRP","XRP"},{"DOGE","Dogecoin"},{"ADA","Cardano"},{"LINK","Chainlink"},{"AVAX","Avalanche"}};
    for (const auto& base : bases) {
        symbols.push_back(base);
        assets.push_back({{"canonical_id","cfss:asset:" + base},{"canonical_name",names.at(base)},
            {"base_symbol",base},{"symbol",base + "USDT"},{"quote_symbol","USDT"}});
    }
    contract["crypto_universe"] = {
        {"artifact_type","cfss_crypto_universe_v1"},{"status","OWNER_MANIFEST_VERIFIED"},
        {"provider_id","owner_manifest"},{"source_endpoint","config/universe.json"},
        {"freshness_status","OWNER_CONFIG"},{"manifest_path","config/universe.json"},
        {"manifest_sha256",std::string(64U,'a')},{"selection_freeze_status","NOT_VERIFIED"},
        {"manifest_loaded_at_ms",1LL},{"canonical_id_namespace","cfss:asset"},
        {"assets",assets},{"selection_freeze",{{"status","NOT_VERIFIED"}}},
        {"symbol_count",9},{"symbols_sha256",std::string(64U,'b')},{"symbols",symbols}};
    contract["market_reference"] = {
        {"schema_version","1.2.0"},{"artifact_type","cfss_market_reference_v1"},{"generated_at_ms",1LL},
        {"overlapping_fields",nlohmann::json::array({"price_usd"})},{"technical_status","INCOMPLETE"},
        {"provider_federation_status","INCOMPLETE"},{"eligibility_status","NOT_VERIFIED"},
        {"underlying_constituent_overlap_status","NOT_VERIFIED"},
        {"price_deviation_calibration_status","NOT_CALIBRATED"},
        {"providers",nlohmann::json::array({
            {{"provider_id","coinpaprika"},{"source_class","market_reference"},{"endpoint","fixture://coinpaprika"},
             {"transport_status","NOT_TESTED"},{"status","UNAVAILABLE"},{"authentication_required",false},
             {"retrieved_at_ms",1},{"http_status",nullptr}},
            {{"provider_id","okx_index"},{"source_class","exchange_index"},{"endpoint","fixture://okx-index"},
             {"transport_status","NOT_TESTED"},{"status","UNAVAILABLE"},{"authentication_required",false},
             {"retrieved_at_ms",1},{"http_status",nullptr}},
            {{"provider_id","defillama_price_oracle"},{"source_class","non_exchange_market_wide_oracle"},
             {"endpoint","fixture://defillama"},{"transport_status","NOT_TESTED"},{"status","UNAVAILABLE"},
             {"authentication_required",false},{"retrieved_at_ms",1},{"http_status",nullptr}},
            {{"provider_id","coinranking_market_aggregator"},{"source_class","non_exchange_market_wide_aggregator"},
             {"endpoint","fixture://coinranking"},{"transport_status","NOT_TESTED"},{"status","UNAVAILABLE"},
             {"authentication_required",true},{"retrieved_at_ms",1},{"http_status",nullptr}}
        })},
        {"coinpaprika",{{"assets",cp}}},{"okx_index",{{"assets",okx}}},
        {"defillama",{{"assets",dl}}},{"coinranking",{{"assets",cr}}},{"cross_source_comparisons",cmp},
        {"market_wide_cross_source_comparisons",mwc}};
}

nlohmann::json sample_contract(std::int64_t now_ms) {
    const auto candle_ms = now_ms - 3'600'000;
    nlohmann::json contract = {
        {"schema_version", "1.2.0"}, {"run_id", "test-run-001"},
        {"scan_id", "scan-aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
        {"acquired_at_utc", "2026-11-17T12:00:00Z"},
        {"window", {{"timeframe", "1h"}, {"start_ms", now_ms - 7'200'000}, {"end_ms", now_ms}}},
        {"provider", {{"primary_provider_id", "okx"}, {"display_name", "OKX public REST"}, {"fallback_used", false}}},
        {"instruments", nlohmann::json::array({
            {
                {"instrument_id", "BTC-USDT-SWAP"}, {"unified_symbol", "BTC/USDT:USDT"},
                {"base", "BTC"}, {"quote", "USDT"}, {"settle", "USDT"},
                {"contract_type", "linear_perpetual"}, {"provider_id", "okx"}, {"timeframe", "1h"},
                {"candles", nlohmann::json::array({
                    {{"timestamp_ms", candle_ms}, {"open", 100.0}, {"high", 105.0},
                     {"low", 99.0}, {"close", 103.0}, {"price_currency", "USDT"}, {"volume", 10.0},
                     {"volume_unit", "contracts"}, {"volume_base", 0.1}, {"volume_base_currency", "BTC"},
                     {"volume_quote", 10.0}, {"volume_quote_currency", "USDT"},
                     {"closed", true}, {"retrieved_at_utc", "2026-11-17T12:00:00Z"}}
                })},
                {"funding", nlohmann::json::array({
                    {{"timestamp_ms", candle_ms}, {"funding_rate", nullptr}, {"funding_rate_unit", "fraction"},
                     {"mark_price", nullptr}, {"mark_price_currency", "USDT"},
                     {"retrieved_at_utc", "2026-11-17T12:00:00Z"}}
                })},
                {"open_interest", nlohmann::json::array({
                    {{"timestamp_ms", candle_ms}, {"open_interest", 1000.0},
                     {"open_interest_unit", "contracts"}, {"open_interest_base", 0.1},
                     {"open_interest_base_currency", "BTC"}, {"open_interest_value_usd", nullptr},
                     {"open_interest_value_currency", "USD"}, {"retrieved_at_utc", "2026-11-17T12:00:00Z"}}
                })},
                {"availability", {{"ohlcv", "AVAILABLE"}, {"funding", "PARTIAL"},
                                  {"open_interest", "PARTIAL"}}},
                {"coverage", {
                    {"ohlcv_rows", 1}, {"funding_rows", 1}, {"open_interest_rows", 1},
                    {"ohlcv_coverage_pct", 100.0}, {"funding_coverage_days", 0.0},
                    {"open_interest_coverage_days", 0.0},
                    {"funding_latest_age_ms", 3'600'000LL},
                    {"funding_max_age_ms", 24LL * 60LL * 60LL * 1000LL},
                    {"funding_freshness_status", "FRESH"},
                    {"open_interest_latest_age_ms", 3'600'000LL},
                    {"open_interest_max_age_ms", 3LL * 60LL * 60LL * 1000LL},
                    {"open_interest_freshness_status", "FRESH"}
                }}
            }
        })}
    };
    add_market_reference_fixture(contract);
    return contract;
}
}
int main() {
    // Provider circuit-breaker opens after consecutive failures and recovers after cooldown.
    cfss::resilience::CircuitBreaker breaker_test(2U, std::chrono::milliseconds(40));
    if (!breaker_test.allow_request()) {
        std::cerr << "Circuit breaker should start CLOSED\n"; return EXIT_FAILURE;
    }
    breaker_test.record_failure();
    breaker_test.record_failure();
    if (breaker_test.state() != "OPEN" || breaker_test.allow_request()) {
        std::cerr << "Circuit breaker did not OPEN after threshold failures\n"; return EXIT_FAILURE;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(55));
    if (!breaker_test.allow_request() || breaker_test.state() != "CLOSED") {
        std::cerr << "Circuit breaker did not recover after cooldown\n"; return EXIT_FAILURE;
    }
    breaker_test.record_failure();
    breaker_test.record_success();
    if (breaker_test.state() != "CLOSED") {
        std::cerr << "Circuit breaker success did not reset failure state\n"; return EXIT_FAILURE;
    }

    // DefiLlama oracle parser: canonical mapping, per-asset timestamps, confidence and fail-closed states.
    const auto reference_assets = sample_contract(cfss::okx::now_ms()).at("crypto_universe").at("assets");
    const auto reference_now = cfss::okx::now_ms();
    // نگاشت فایل نسخه‌دار باید دقیقاً با نگاشت کامپایل‌شدهٔ آداپتور یکسان باشد.
    std::ifstream coinranking_mapping_file(std::string(CFSS_REPO_ROOT) +
        "/config/provider-mappings/coinranking.v1.json");
    if (!coinranking_mapping_file) {
        std::cerr << "Coinranking provider mapping file missing\n"; return EXIT_FAILURE;
    }
    nlohmann::json coinranking_mapping_manifest;
    try { coinranking_mapping_file >> coinranking_mapping_manifest; }
    catch (...) {
        std::cerr << "Coinranking provider mapping file invalid JSON\n"; return EXIT_FAILURE;
    }
    if (coinranking_mapping_manifest.value("schema_version", std::string{}) != "1.0.0" ||
        coinranking_mapping_manifest.value("provider_id", std::string{}) != "coinranking_market_aggregator" ||
        coinranking_mapping_manifest.value("mapping_method", std::string{}) != "coinmarketcap_id" ||
        !coinranking_mapping_manifest.contains("assets") ||
        !coinranking_mapping_manifest.at("assets").is_array() ||
        coinranking_mapping_manifest.at("assets").size() != 9U) {
        std::cerr << "Coinranking mapping manifest contract invalid\n"; return EXIT_FAILURE;
    }
    std::set<std::string> coinranking_mapping_ids;
    std::set<std::int64_t> coinranking_cmc_ids;
    for (const auto& item : coinranking_mapping_manifest.at("assets")) {
        const auto id = item.value("canonical_id", std::string{});
        const auto symbol = item.value("base_symbol", std::string{});
        const auto name = item.value("canonical_name", std::string{});
        const auto cmc_id = item.value("coinmarketcap_id", std::int64_t{0});
        const auto found = std::find_if(cfss::coinranking::canonical_mappings().begin(),
            cfss::coinranking::canonical_mappings().end(),
            [&](const auto& mapping) { return mapping.canonical_id == id; });
        if (found == cfss::coinranking::canonical_mappings().end() ||
            found->symbol != symbol || found->name != name || found->coinmarketcap_id != cmc_id ||
            !coinranking_mapping_ids.insert(id).second || !coinranking_cmc_ids.insert(cmc_id).second) {
            std::cerr << "Coinranking mapping file/code mismatch or duplicate ID\n"; return EXIT_FAILURE;
        }
    }
    if (coinranking_mapping_ids.size() != 9U || coinranking_cmc_ids.size() != 9U) {
        std::cerr << "Coinranking mapping uniqueness failed\n"; return EXIT_FAILURE;
    }
    nlohmann::json defillama_payload{{"coins", nlohmann::json::object()}};
    const std::map<std::string, std::string> oracle_ids{
        {"BTC","bitcoin"},{"ETH","ethereum"},{"SOL","solana"},{"BNB","binancecoin"},
        {"XRP","ripple"},{"DOGE","dogecoin"},{"ADA","cardano"},{"LINK","chainlink"},{"AVAX","avalanche-2"}};
    for (const auto& asset : reference_assets) {
        const auto base = asset.at("base_symbol").get<std::string>();
        defillama_payload["coins"]["coingecko:" + oracle_ids.at(base)] = {
            {"symbol",base},{"price",100.0},{"timestamp",reference_now / 1000LL},{"confidence",0.99}
        };
    }
    const auto defillama_live = cfss::defillama::parse_prices_response(
        defillama_payload, reference_assets, reference_now);
    if (defillama_live.at("provider").value("status", std::string{}) != "LIVE" ||
        defillama_live.at("assets").size() != 9U ||
        defillama_live.at("assets").at(0).value("data_quality", std::string{}) != "REAL") {
        std::cerr << "DefiLlama live reference parse failed\\n"; return EXIT_FAILURE;
    }
    auto low_confidence_payload = defillama_payload;
    low_confidence_payload["coins"]["coingecko:bitcoin"]["confidence"] = 0.89;
    const auto low_confidence = cfss::defillama::parse_prices_response(
        low_confidence_payload, reference_assets, reference_now);
    if (low_confidence.at("assets").at(0).value("data_quality", std::string{}) != "PROXY" ||
        low_confidence.at("provider").value("status", std::string{}) != "DEGRADED") {
        std::cerr << "DefiLlama low-confidence data was not downgraded\\n"; return EXIT_FAILURE;
    }
    auto stale_payload = defillama_payload;
    stale_payload["coins"]["coingecko:bitcoin"]["timestamp"] = reference_now / 1000LL - 3600LL;
    const auto stale_reference = cfss::defillama::parse_prices_response(
        stale_payload, reference_assets, reference_now);
    if (stale_reference.at("assets").at(0).value("freshness_status", std::string{}) != "STALE" ||
        stale_reference.at("assets").at(0).value("data_quality", std::string{}) != "PROXY") {
        std::cerr << "DefiLlama stale data was not downgraded\\n"; return EXIT_FAILURE;
    }
    auto missing_payload = defillama_payload;
    missing_payload["coins"].erase("coingecko:bitcoin");
    const auto missing_reference = cfss::defillama::parse_prices_response(
        missing_payload, reference_assets, reference_now);
    if (missing_reference.at("assets").at(0).value("mapping_status", std::string{}) != "NOT_FOUND" ||
        missing_reference.at("assets").at(0).value("data_quality", std::string{}) != "UNAVAILABLE") {
        std::cerr << "DefiLlama missing asset did not fail closed\\n"; return EXIT_FAILURE;
    }
    auto mismatched_payload = defillama_payload;
    mismatched_payload["coins"]["coingecko:bitcoin"]["symbol"] = "WRONG";
    const auto mismatched_reference = cfss::defillama::parse_prices_response(
        mismatched_payload, reference_assets, reference_now);
    if (mismatched_reference.at("assets").at(0).value("mapping_status", std::string{}) != "SYMBOL_MISMATCH") {
        std::cerr << "DefiLlama canonical symbol mismatch was accepted\\n"; return EXIT_FAILURE;
    }

    const auto disabled_defillama = cfss::defillama::unavailable_bundle(
        reference_assets, reference_now, "DISABLED_PENDING_TERMS_AND_TERRITORIAL_REVIEW");
    if (disabled_defillama.at("provider").value("status", std::string{}) != "UNAVAILABLE" ||
        disabled_defillama.at("provider").value("error_code", std::string{}) !=
            "DISABLED_PENDING_TERMS_AND_TERRITORIAL_REVIEW") {
        std::cerr << "DefiLlama unverified-provider default-off guard failed\\n"; return EXIT_FAILURE;
    }

    // Coinranking spot-reference adapter: exact CMC-ID mapping, priceAt freshness and fail-closed behavior.
    nlohmann::json coinranking_list{{"status","success"},{"data",{{"coins",nlohmann::json::array()}}}};
    std::map<std::string, nlohmann::json> coinranking_details;
    std::map<std::string, long> coinranking_http_statuses;
    for (const auto& asset : reference_assets) {
        const auto* mapping = cfss::coinranking::mapping_for(asset);
        if (mapping == nullptr) {
            std::cerr << "Coinranking canonical mapping fixture invalid\n"; return EXIT_FAILURE;
        }
        const auto id = asset.at("canonical_id").get<std::string>();
        const auto uuid = "fixture-uuid-" + mapping->symbol;
        coinranking_list["data"]["coins"].push_back({
            {"uuid",uuid},{"symbol",mapping->symbol},{"name",mapping->name},
            {"coinMarketCapId",mapping->coinmarketcap_id}
        });
        coinranking_details[id] = {
            {"status","success"},
            {"data",{{"coin",{
                {"uuid",uuid},{"symbol",mapping->symbol},{"name",mapping->name},
                {"coinMarketCapId",mapping->coinmarketcap_id},{"price","100.25"},
                {"priceAt",reference_now / 1000LL},{"numberOfMarkets",250},
                {"numberOfExchanges",18},{"lowVolume",false}
            }}}}
        };
        coinranking_http_statuses[id] = 200L;
    }
    const auto coinranking_live = cfss::coinranking::parse_response_payloads(
        coinranking_list, coinranking_details, reference_assets, reference_now,
        200L, coinranking_http_statuses);
    if (coinranking_live.at("provider").value("status", std::string{}) != "LIVE" ||
        coinranking_live.at("assets").size() != 9U ||
        coinranking_live.at("assets").at(0).value("data_quality", std::string{}) != "REAL" ||
        coinranking_live.at("assets").at(0).value("confidence_status", std::string{}) != "NOT_PROVIDED") {
        std::cerr << "Coinranking live parser or confidence honesty failed\n"; return EXIT_FAILURE;
    }

    auto coinranking_stale_details = coinranking_details;
    coinranking_stale_details["cfss:asset:BTC"]["data"]["coin"]["priceAt"] =
        reference_now / 1000LL - 3600LL;
    const auto coinranking_stale = cfss::coinranking::parse_response_payloads(
        coinranking_list, coinranking_stale_details, reference_assets, reference_now,
        200L, coinranking_http_statuses);
    if (coinranking_stale.at("assets").at(0).value("freshness_status", std::string{}) != "STALE" ||
        coinranking_stale.at("assets").at(0).value("data_quality", std::string{}) != "PROXY" ||
        coinranking_stale.at("provider").value("status", std::string{}) != "DEGRADED") {
        std::cerr << "Coinranking stale price was not downgraded\n"; return EXIT_FAILURE;
    }

    auto coinranking_low_volume_details = coinranking_details;
    coinranking_low_volume_details["cfss:asset:BTC"]["data"]["coin"]["lowVolume"] = true;
    const auto coinranking_low_volume = cfss::coinranking::parse_response_payloads(
        coinranking_list, coinranking_low_volume_details, reference_assets, reference_now,
        200L, coinranking_http_statuses);
    if (coinranking_low_volume.at("assets").at(0).value("data_quality", std::string{}) != "PROXY" ||
        !coinranking_low_volume.at("assets").at(0).value("low_volume", false)) {
        std::cerr << "Coinranking low-volume flag was not downgraded\n"; return EXIT_FAILURE;
    }

    auto coinranking_missing_low_volume_details = coinranking_details;
    coinranking_missing_low_volume_details["cfss:asset:BTC"]["data"]["coin"].erase("lowVolume");
    const auto coinranking_missing_low_volume = cfss::coinranking::parse_response_payloads(
        coinranking_list, coinranking_missing_low_volume_details, reference_assets, reference_now,
        200L, coinranking_http_statuses);
    if (coinranking_missing_low_volume.at("assets").at(0).value("data_quality", std::string{}) != "UNAVAILABLE" ||
        !coinranking_missing_low_volume.at("assets").at(0).at("low_volume").is_null()) {
        std::cerr << "Coinranking missing low-volume status did not fail closed\n"; return EXIT_FAILURE;
    }

    auto coinranking_bad_mapping = coinranking_list;
    coinranking_bad_mapping["data"]["coins"][0]["symbol"] = "WRONG";
    const auto coinranking_mapping_mismatch = cfss::coinranking::parse_response_payloads(
        coinranking_bad_mapping, coinranking_details, reference_assets, reference_now,
        200L, coinranking_http_statuses);
    if (coinranking_mapping_mismatch.at("assets").at(0).value("mapping_status", std::string{}) !=
            "CMC_ID_SYMBOL_MISMATCH" ||
        coinranking_mapping_mismatch.at("assets").at(0).value("data_quality", std::string{}) != "UNAVAILABLE") {
        std::cerr << "Coinranking CMC-ID/symbol mismatch was accepted\n"; return EXIT_FAILURE;
    }

    auto coinranking_bad_detail = coinranking_details;
    coinranking_bad_detail["cfss:asset:BTC"]["data"]["coin"]["coinMarketCapId"] = 999;
    const auto coinranking_detail_mismatch = cfss::coinranking::parse_response_payloads(
        coinranking_list, coinranking_bad_detail, reference_assets, reference_now,
        200L, coinranking_http_statuses);
    if (coinranking_detail_mismatch.at("assets").at(0).value("data_quality", std::string{}) != "UNAVAILABLE" ||
        coinranking_detail_mismatch.at("assets").at(0).value("error_code", std::string{}) !=
            "COINRANKING_DETAIL_IDENTITY_MISMATCH") {
        std::cerr << "Coinranking detail identity mismatch was accepted\n"; return EXIT_FAILURE;
    }

    const auto coinranking_no_key = cfss::coinranking::unavailable_bundle(
        reference_assets, reference_now, "MISSING_API_KEY");
    if (coinranking_no_key.at("provider").value("status", std::string{}) != "UNAVAILABLE" ||
        coinranking_no_key.at("provider").value("error_code", std::string{}) != "MISSING_API_KEY" ||
        coinranking_no_key.at("assets").at(0).value("mapping_status", std::string{}) != "NOT_TESTED") {
        std::cerr << "Coinranking missing-key default-off guard failed\n"; return EXIT_FAILURE;
    }

    // Disabled providers must not be credited as if their data had been used.
    const auto disabled_public_reference = cfss::okx::sanitize_market_reference_for_publication(
        sample_contract(reference_now).at("market_reference"));
    if (disabled_public_reference["attribution"].size() != 1U) {
        std::cerr << "Disabled Coinranking provider was incorrectly attributed\n"; return EXIT_FAILURE;
    }

    // Public signals artifacts must not republish provider market data.
    auto private_reference = sample_contract(reference_now).at("market_reference");
    private_reference["providers"][3]["status"] = "LIVE";
    private_reference["coinpaprika"]["assets"][0]["price_usd"] = 123.45;
    private_reference["coinpaprika"]["assets"][0]["spot_volume_24h_usd"] = 987654.0;
    private_reference["coinpaprika"]["assets"][0]["market_cap_usd"] = 456789.0;
    private_reference["okx_index"]["assets"][0]["price_usd"] = 123.40;
    private_reference["defillama"]["assets"][0]["price_usd"] = 123.42;
    private_reference["defillama"]["assets"][0]["confidence"] = 0.99;
    private_reference["coinranking"]["assets"][0]["price_usd"] = 123.43;
    private_reference["cross_source_comparisons"][0]["coinpaprika_price_usd"] = 123.45;
    private_reference["cross_source_comparisons"][0]["okx_index_price_usd"] = 123.40;
    private_reference["cross_source_comparisons"][0]["price_deviation_pct"] = 0.04;
    private_reference["market_wide_cross_source_comparisons"][0]["coinpaprika_price_usd"] = 123.45;
    private_reference["market_wide_cross_source_comparisons"][0]["defillama_price_usd"] = 123.42;
    private_reference["market_wide_cross_source_comparisons"][0]["coinranking_price_usd"] = 123.43;
    private_reference["market_wide_cross_source_comparisons"][0]["price_deviation_pct"] = 0.02;
    private_reference["market_wide_cross_source_comparisons"][0]["comparison_status"] = "LIVE_OVERLAP_UNCALIBRATED";
    const auto public_reference = cfss::okx::sanitize_market_reference_for_publication(private_reference);
    if (public_reference.value("publication_status", std::string{}) != "SANITIZED_PUBLIC_SUMMARY" ||
        public_reference["attribution"].at(0).value("credit", std::string{}) != "Powered by CoinPaprika" ||
        !public_reference["coinpaprika"]["assets"][0]["price_usd"].is_null() ||
        !public_reference["coinpaprika"]["assets"][0]["spot_volume_24h_usd"].is_null() ||
        !public_reference["coinpaprika"]["assets"][0]["market_cap_usd"].is_null() ||
        !public_reference["okx_index"]["assets"][0]["price_usd"].is_null() ||
        !public_reference["defillama"]["assets"][0]["price_usd"].is_null() ||
        !public_reference["defillama"]["assets"][0]["confidence"].is_null() ||
        !public_reference["coinranking"]["assets"][0]["price_usd"].is_null() ||
        !public_reference["market_wide_cross_source_comparisons"][0]["coinranking_price_usd"].is_null() ||
        public_reference["attribution"].size() != 2U ||
        public_reference["attribution"].at(1).value("credit", std::string{}) != "Data by Coinranking" ||
        !public_reference["cross_source_comparisons"][0]["price_deviation_pct"].is_null() ||
        public_reference["market_wide_cross_source_comparisons"][0].value("comparison_status", std::string{}) != "REDACTED_FOR_PUBLICATION" ||
        !public_reference["market_wide_cross_source_comparisons"][0]["price_deviation_pct"].is_null() ||
        private_reference["coinpaprika"]["assets"][0].value("price_usd", 0.0) != 123.45) {
        std::cerr << "Public market-reference redaction or source immutability guard failed\\n"; return EXIT_FAILURE;
    }

    // KuCoin public fallback parsing and unit normalization tests.
    const nlohmann::json kucoin_contract_row = {
        {"symbol", "XBTUSDTM"}, {"baseCurrency", "XBT"},
        {"quoteCurrency", "USDT"}, {"settleCurrency", "USDT"},
        {"status", "Open"}, {"isInverse", false}, {"expireDate", nullptr},
        {"multiplier", 0.001}, {"tickSize", 0.1}, {"lotSize", 1},
        {"turnoverOf24h", 100000000.0}, {"firstOpenDate", 1700000000000LL}
    };
    const auto parsed_kucoin_contract = cfss::kucoin::parse_contract(kucoin_contract_row);
    if (!parsed_kucoin_contract || parsed_kucoin_contract->base != "BTC" ||
        parsed_kucoin_contract->symbol != "XBTUSDTM" ||
        std::abs(parsed_kucoin_contract->multiplier - 0.001) > 1e-12 ||
        !cfss::kucoin::find_contract(std::vector<cfss::kucoin::Contract>{*parsed_kucoin_contract}, "BTC")) {
        std::cerr << "KuCoin BTC contract normalization failed\n"; return EXIT_FAILURE;
    }
    // خطاهای KuCoin باید آرایهٔ تخت و خالی باشند، نه آرایه‌ای شامل یک آرایهٔ خالی.
    cfss::kucoin::Bundle empty_kucoin_bundle{};
    if (!empty_kucoin_bundle.errors.is_array() || !empty_kucoin_bundle.errors.empty()) {
        std::cerr << "KuCoin fallback error-list default shape failed\n"; return EXIT_FAILURE;
    }
    empty_kucoin_bundle.errors.push_back("open_interest:test_unavailable");
    if (empty_kucoin_bundle.errors.size() != 1U ||
        !empty_kucoin_bundle.errors[0].is_string()) {
        std::cerr << "KuCoin fallback error-list item type failed\n"; return EXIT_FAILURE;
    }

    auto inverse_contract_row = kucoin_contract_row;
    inverse_contract_row["isInverse"] = true;
    if (cfss::kucoin::parse_contract(inverse_contract_row)) {
        std::cerr << "Inverse KuCoin contract was not excluded\n"; return EXIT_FAILURE;
    }

    const std::int64_t kucoin_sample_ts = 1'760'000'000'000LL;
    const auto kucoin_retrieved_at = std::string{"2026-11-25T00:00:00Z"};
    const nlohmann::json kucoin_candle_rows = nlohmann::json::array({
        nlohmann::json::array({kucoin_sample_ts, "100.0", "105.0", "99.0", "103.0", "602", "69424.9528"}),
        nlohmann::json::array({kucoin_sample_ts + 1'800'000LL, "100.0", "105.0", "99.0", "103.0", "10", "1000"})
    });
    const auto kucoin_candles = cfss::kucoin::parse_candle_rows(
        kucoin_candle_rows, *parsed_kucoin_contract, kucoin_sample_ts,
        kucoin_sample_ts + cfss::kucoin::kHourMs, kucoin_retrieved_at);
    if (kucoin_candles.size() != 1U ||
        std::abs(kucoin_candles[0].value("volume_base", 0.0) - 0.602) > 1e-12 ||
        std::abs(kucoin_candles[0].value("volume_quote", 0.0) - 69424.9528) > 1e-8 ||
        kucoin_candles[0].value("volume_unit", std::string{}) != "contracts") {
        std::cerr << "KuCoin candle contract-to-base normalization failed\n"; return EXIT_FAILURE;
    }

    const nlohmann::json kucoin_funding_rows = nlohmann::json::array({
        {{"timepoint", kucoin_sample_ts}, {"fundingRate", "0.0001"}}
    });
    const auto kucoin_funding = cfss::kucoin::parse_funding_rows(
        kucoin_funding_rows, kucoin_sample_ts, kucoin_sample_ts + cfss::kucoin::kHourMs,
        kucoin_retrieved_at);
    if (kucoin_funding.size() != 1U ||
        std::abs(kucoin_funding[0].value("funding_rate", 0.0) - 0.0001) > 1e-12 ||
        !kucoin_funding[0].at("mark_price").is_null()) {
        std::cerr << "KuCoin funding normalization failed\n"; return EXIT_FAILURE;
    }

    const nlohmann::json kucoin_oi_rows = nlohmann::json::array({
        {{"ts", kucoin_sample_ts}, {"openInterest", "4615535"}}
    });
    const auto kucoin_oi = cfss::kucoin::parse_open_interest_rows(
        kucoin_oi_rows, *parsed_kucoin_contract, kucoin_sample_ts,
        kucoin_sample_ts + cfss::kucoin::kHourMs, kucoin_retrieved_at);
    if (kucoin_oi.size() != 1U ||
        std::abs(kucoin_oi[0].value("open_interest_base", 0.0) - 4615.535) > 1e-9 ||
        !kucoin_oi[0].at("open_interest_value_usd").is_null()) {
        std::cerr << "KuCoin open-interest unit normalization failed\n"; return EXIT_FAILURE;
    }

    const auto kucoin_oi_url = cfss::kucoin::open_interest_request_url(
        *parsed_kucoin_contract, kucoin_sample_ts,
        kucoin_sample_ts + cfss::kucoin::kHourMs);
    if (kucoin_oi_url.find("startAt=1760000000000") == std::string::npos ||
        kucoin_oi_url.find("endAt=1760003600000") == std::string::npos ||
        kucoin_oi_url.find("pageSize=100") == std::string::npos ||
        kucoin_oi_url.find("interval=1hour") == std::string::npos) {
        std::cerr << "KuCoin OI request must use verified millisecond bounds and bounded pagination\\n";
        return EXIT_FAILURE;
    }
    if (!cfss::kucoin::should_fetch_next_open_interest_page(
            100U, kucoin_sample_ts, kucoin_sample_ts - cfss::kucoin::kHourMs) ||
        cfss::kucoin::should_fetch_next_open_interest_page(
            99U, kucoin_sample_ts, kucoin_sample_ts - cfss::kucoin::kHourMs) ||
        cfss::kucoin::should_fetch_next_open_interest_page(
            100U, kucoin_sample_ts, kucoin_sample_ts)) {
        std::cerr << "KuCoin OI pagination must use raw response size after boundary filtering\\n";
        return EXIT_FAILURE;
    }

    bool kucoin_oi_page_limit_rejected = false;
    try {
        (void)cfss::kucoin::open_interest_request_url(
            *parsed_kucoin_contract, kucoin_sample_ts,
            kucoin_sample_ts + cfss::kucoin::kHourMs, 500U);
    } catch (const std::invalid_argument&) {
        kucoin_oi_page_limit_rejected = true;
    }
    if (!kucoin_oi_page_limit_rejected) {
        std::cerr << "KuCoin OI invalid page size was not rejected locally\\n";
        return EXIT_FAILURE;
    }

    const std::string input = std::string{"quote: \""} + '\n' + '\t';
    if (cfss::json_escape(input) != "quote: \\\"\\n\\t") {
        std::cerr << "JSON escaping test failed\n"; return EXIT_FAILURE;
    }
    const auto levels = cfss::calculate_long_levels(65000.0, 64000.0);
    if (levels.entry_price != 65000.0 || levels.stop_loss != 64000.0 ||
        levels.take_profit != 67000.0 || std::abs(levels.risk_reward - 2.0) > 1e-12 ||
        levels.used_fallback) {
        std::cerr << "Five-candle low LONG level calculation failed\n"; return EXIT_FAILURE;
    }
    const auto fallback = cfss::calculate_long_levels(65000.0, 0.0);
    if (std::abs(fallback.stop_loss - 64350.0) > 1e-9 ||
        std::abs(fallback.take_profit - 66300.0) > 1e-9 ||
        std::abs(fallback.risk_reward - 2.0) > 1e-12 || !fallback.used_fallback) {
        std::cerr << "Invalid stop 1% fallback calculation failed\n"; return EXIT_FAILURE;
    }

    nlohmann::json short_oi = nlohmann::json::array();
    for (std::int64_t i = 0; i < 99; ++i) {
        short_oi.push_back({{"timestamp_ms", 1'700'000'000'000LL + i * 3'600'000LL},
                            {"open_interest", 1000.0}});
    }
    nlohmann::json full_oi = nlohmann::json::array();
    for (std::int64_t i = 0; i < 720; ++i) {
        full_oi.push_back({{"timestamp_ms", 1'700'000'000'000LL + i * 3'600'000LL},
                           {"open_interest", 1000.0}});
    }
    if (cfss::okx::availability(short_oi, "open_interest", 29.0) != "PARTIAL" ||
        cfss::okx::availability(full_oi, "open_interest", 29.0) != "AVAILABLE" ||
        cfss::okx::availability(nlohmann::json::array(), "open_interest", 29.0) != "UNAVAILABLE") {
        std::cerr << "Open-interest 30-day coverage gate failed\n"; return EXIT_FAILURE;
    }

    // پوشش باید روی شبکهٔ timestamp کندل سنجیده شود؛ ردیف اضافه نباید جای کندل گمشده را بگیرد.
    const std::int64_t coverage_start_ms = 3'600'000LL;
    const std::int64_t coverage_end_ms = coverage_start_ms + 17'532LL * 3'600'000LL;
    const std::int64_t listing_time_ms =
        coverage_end_ms - 9'181LL * 3'600'000LL - 45LL * 60'000LL;
    const auto full_window_rows = cfss::okx::expected_ohlcv_rows(
        coverage_start_ms, coverage_end_ms, 0);
    const auto listed_window_rows = cfss::okx::expected_ohlcv_rows(
        coverage_start_ms, coverage_end_ms, listing_time_ms);
    const auto first_listed_candle = listing_time_ms - (listing_time_ms % 3'600'000LL);
    nlohmann::json listed_rows = nlohmann::json::array();
    for (std::int64_t i = 0; i < listed_window_rows; ++i)
        listed_rows.push_back({{"timestamp_ms", first_listed_candle + i * 3'600'000LL}});
    const auto listed_full_coverage = cfss::okx::ohlcv_coverage_pct(
        listed_rows, coverage_start_ms, coverage_end_ms, listing_time_ms);
    auto missing_with_extra = listed_rows;
    missing_with_extra.erase(missing_with_extra.begin() + 1);
    missing_with_extra.insert(missing_with_extra.begin(),
        nlohmann::json{{"timestamp_ms", first_listed_candle - 3'600'000LL}});
    const auto listed_missing_one = cfss::okx::ohlcv_coverage_pct(
        missing_with_extra, coverage_start_ms, coverage_end_ms, listing_time_ms);
    auto duplicate_rows = listed_rows;
    duplicate_rows.push_back(listed_rows.back());
    auto off_grid_rows = listed_rows;
    off_grid_rows[1]["timestamp_ms"] = off_grid_rows[1]["timestamp_ms"].get<std::int64_t>() + 1;
    if (full_window_rows != 17532 || listed_window_rows != 9182 ||
        listed_full_coverage != 100.0 ||
        !cfss::okx::ohlcv_series_complete(listed_rows, coverage_start_ms, coverage_end_ms, listing_time_ms) ||
        listed_missing_one >= 100.0 ||
        cfss::okx::ohlcv_series_complete(missing_with_extra, coverage_start_ms, coverage_end_ms, listing_time_ms) ||
        cfss::okx::ohlcv_series_complete(duplicate_rows, coverage_start_ms, coverage_end_ms, listing_time_ms) ||
        cfss::okx::ohlcv_series_complete(off_grid_rows, coverage_start_ms, coverage_end_ms, listing_time_ms)) {
        std::cerr << "Exact listing-aware OHLCV timestamp coverage gate failed\n"; return EXIT_FAILURE;
    }

    const std::int64_t freshness_reference_ms = 1'800'000'000'000LL;
    nlohmann::json funding_fresh_rows = nlohmann::json::array();
    for (std::int64_t i = 0; i < 4; ++i)
        funding_fresh_rows.push_back({{"timestamp_ms", freshness_reference_ms -
            40LL * 60LL * 60LL * 1000LL + i * 8LL * 60LL * 60LL * 1000LL}});
    const auto funding_freshness = cfss::okx::evaluate_series_freshness(
        funding_fresh_rows, freshness_reference_ms, 2LL, 24LL * 60LL * 60LL * 1000LL);
    auto funding_stale_rows = funding_fresh_rows;
    for (auto& row : funding_stale_rows) row["timestamp_ms"] =
        row["timestamp_ms"].get<std::int64_t>() - 1LL;
    const auto funding_stale_freshness = cfss::okx::evaluate_series_freshness(
        funding_stale_rows, freshness_reference_ms, 2LL, 24LL * 60LL * 60LL * 1000LL);
    nlohmann::json oi_fresh_rows = nlohmann::json::array();
    for (std::int64_t i = 0; i < 4; ++i)
        oi_fresh_rows.push_back({{"timestamp_ms", freshness_reference_ms -
            6LL * 60LL * 60LL * 1000LL + i * 60LL * 60LL * 1000LL}});
    const auto oi_freshness = cfss::okx::evaluate_series_freshness(
        oi_fresh_rows, freshness_reference_ms, 3LL, 3LL * 60LL * 60LL * 1000LL);
    auto oi_stale_rows = oi_fresh_rows;
    for (auto& row : oi_stale_rows) row["timestamp_ms"] =
        row["timestamp_ms"].get<std::int64_t>() - 1LL;
    const auto oi_stale_freshness = cfss::okx::evaluate_series_freshness(
        oi_stale_rows, freshness_reference_ms, 3LL, 3LL * 60LL * 60LL * 1000LL);
    if (funding_freshness.status != "FRESH" ||
        funding_freshness.latest_age_ms != 16LL * 60LL * 60LL * 1000LL ||
        funding_freshness.max_age_ms != 16LL * 60LL * 60LL * 1000LL ||
        funding_stale_freshness.status != "STALE" ||
        oi_freshness.status != "FRESH" ||
        oi_freshness.latest_age_ms != 3LL * 60LL * 60LL * 1000LL ||
        oi_freshness.max_age_ms != 3LL * 60LL * 60LL * 1000LL ||
        oi_stale_freshness.status != "STALE") {
        std::cerr << "Funding/OI freshness cadence gate failed\n"; return EXIT_FAILURE;
    }

    const nlohmann::json valid_ticker = {{"last", "50000"}, {"volCcy24h", "250"}, {"vol24h", "250"}};
    const nlohmann::json ambiguous_ticker = {{"last", "50000"}, {"vol24h", "250"}};
    const auto turnover = cfss::okx::quote_turnover_usd(valid_ticker);
    // متادیتای cache باید با پنجرهٔ واقعی دادهٔ ذخیره‌شده منطبق باشد.
    const std::int64_t cache_previous_start = 100LL * 3'600'000LL;
    const std::int64_t cache_current_start = 101LL * 3'600'000LL;
    const std::int64_t cache_previous_end = 103LL * 3'600'000LL;
    const std::int64_t cache_current_end = 104LL * 3'600'000LL;
    nlohmann::json old_cached_instrument = {
        {"instrument_id", "BTC-USDT-SWAP"}, {"listing_time_ms", 0},
        {"candles", nlohmann::json::array({
            {{"timestamp_ms", cache_previous_start}},
            {{"timestamp_ms", cache_previous_start + 3'600'000LL}},
            {{"timestamp_ms", cache_previous_start + 2LL * 3'600'000LL}}
        })}
    };
    nlohmann::json old_cache_entries = nlohmann::json::object();
    old_cache_entries["BTC-USDT-SWAP"] = cfss::okx::make_cache_entry(
        old_cached_instrument, cache_previous_start, cache_previous_end);
    nlohmann::json old_cache = {
        {"instruments", nlohmann::json::array({old_cached_instrument})},
        {"cache_entries", old_cache_entries}
    };
    nlohmann::json refreshed_instrument = {
        {"instrument_id", "BTC-USDT-SWAP"}, {"listing_time_ms", 0},
        {"candles", nlohmann::json::array({
            {{"timestamp_ms", cache_current_start}},
            {{"timestamp_ms", cache_current_start + 3'600'000LL}},
            {{"timestamp_ms", cache_current_start + 2LL * 3'600'000LL}}
        })}
    };
    const auto refreshed_snapshot = cfss::okx::make_market_cache_snapshot(
        old_cache, nlohmann::json::array({refreshed_instrument}),
        cache_current_start, cache_current_end);
    if (refreshed_snapshot.at("cache_entries").at("BTC-USDT-SWAP")
            .at("window_start_ms") != cache_current_start ||
        refreshed_snapshot.at("instruments").at(0).at("candles").at(0)
            .at("timestamp_ms") != cache_current_start) {
        std::cerr << "Market cache window metadata does not match retained OHLCV\n";
        return EXIT_FAILURE;
    }

    if (!turnover || std::abs(*turnover - 12500000.0) > 1e-9 ||
        cfss::okx::quote_turnover_usd(ambiguous_ticker).has_value() ||
        !cfss::okx::passes_liquidity(10000000.01) ||
        cfss::okx::passes_liquidity(10000000.0) ||
        cfss::okx::passes_liquidity(std::numeric_limits<double>::quiet_NaN())) {
        std::cerr << "Quote-notional conversion or strict liquidity threshold failed\n"; return EXIT_FAILURE;
    }
    const nlohmann::json valid_contract = {
        {"state","live"},{"settleCcy","USDT"},{"ctType","linear"},{"ctValCcy","BTC"},
        {"ctVal","0.01"},{"ctMult","1"},{"tickSz","0.1"},{"lotSz","1"},
        {"minSz","1"},{"listTime","1600000000000"}
    };
    auto invalid_contract = valid_contract;
    invalid_contract["ctMult"] = "";
    if (!cfss::okx::valid_linear_usdt_contract(valid_contract,"BTC") ||
        cfss::okx::valid_linear_usdt_contract(invalid_contract,"BTC") ||
        cfss::okx::valid_linear_usdt_contract(valid_contract,"ETH")) {
        std::cerr << "Linear USDT perpetual contract metadata gate failed\n"; return EXIT_FAILURE;
    }

    const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    auto zero_oi_contract = sample_contract(now_ms);
    zero_oi_contract["instruments"][0]["open_interest"][0]["open_interest"] = 0.0;
    zero_oi_contract["instruments"][0]["open_interest"][0]["open_interest_base"] = 0.0;
    const auto normalized_oi_count =
        cfss::okx::normalize_open_interest_rows(zero_oi_contract["instruments"][0]["open_interest"]);
    zero_oi_contract["instruments"][0]["funding"][0]["funding_rate"] = 0.0001;
    zero_oi_contract["instruments"][0]["funding"][0]["mark_price"] = 100.0;
    zero_oi_contract["instruments"][0]["availability"]["funding"] = "AVAILABLE";
    zero_oi_contract["instruments"][0]["availability"]["open_interest"] = "PARTIAL";
    if (normalized_oi_count != 1U ||
        !zero_oi_contract["instruments"][0]["open_interest"][0]["open_interest"].is_null() ||
        zero_oi_contract["instruments"][0]["open_interest"][0]["open_interest_base"] != 0.0) {
        std::cerr << "Zero/invalid open-interest normalization failed\n";
        return EXIT_FAILURE;
    }
    const auto zero_oi_artifact = cfss::build_l2_artifact(zero_oi_contract, now_ms);
    if (zero_oi_artifact["instruments"][0]["state"] != "MARKET_DATA_DEGRADED" ||
        zero_oi_artifact["instruments"][0]["reason_code"] != "OPEN_INTEREST_DATA_DEGRADED") {
        std::cerr << "Invalid open-interest did not fail closed as partial data\\n";
        return EXIT_FAILURE;
    }

    const auto contract = sample_contract(now_ms);
    const auto artifact = cfss::build_l2_artifact(contract, now_ms);
    const auto atomic_test_dir = std::filesystem::temp_directory_path() /
        ("cfss-atomic-test-" + std::to_string(now_ms));
    const auto atomic_test_file = atomic_test_dir / "state.json";
    const std::string atomic_expected = std::string{R"({"status":"PENDING"})"} + "\n";
    cfss::write_file_atomic(atomic_test_file, atomic_expected);
    std::ifstream atomic_input(atomic_test_file, std::ios::binary);
    const std::string atomic_content{std::istreambuf_iterator<char>{atomic_input},
                                    std::istreambuf_iterator<char>{}};
    if (atomic_content != atomic_expected) {
        std::cerr << "Atomic state persistence content test failed\n";
        std::filesystem::remove_all(atomic_test_dir);
        return EXIT_FAILURE;
    }
    bool immutable_write_rejected = false;
    try { cfss::write_file_atomic(atomic_test_file, "overwrite", true); }
    catch (const std::runtime_error&) { immutable_write_rejected = true; }
    if (!immutable_write_rejected) {
        std::cerr << "Immutable artifact overwrite was not rejected\n";
        std::filesystem::remove_all(atomic_test_dir);
        return EXIT_FAILURE;
    }
    const std::string refreshed_cache = std::string{R"({"revision":2})"} + "\n";
    cfss::write_file_atomic(atomic_test_file, refreshed_cache, false);
    std::ifstream refreshed_input(atomic_test_file, std::ios::binary);
    const std::string refreshed_content{std::istreambuf_iterator<char>{refreshed_input},
                                        std::istreambuf_iterator<char>{}};
    if (refreshed_content != refreshed_cache) {
        std::cerr << "Atomic refresh of mutable cache failed\n";
        std::filesystem::remove_all(atomic_test_dir);
        return EXIT_FAILURE;
    }
    std::filesystem::remove_all(atomic_test_dir);
    auto hashed_artifact = artifact;
    cfss::add_artifact_hash(hashed_artifact);
    if (!cfss::verify_artifact_hash(hashed_artifact)) {
        std::cerr << "Immutable artifact SHA-256 verification failed\n"; return EXIT_FAILURE;
    }
    hashed_artifact["instruments"][0]["state"] = "BUY_NOW";
    if (cfss::verify_artifact_hash(hashed_artifact)) {
        std::cerr << "Tampered artifact passed SHA-256 verification\n"; return EXIT_FAILURE;
    }
    const auto& item = artifact.at("instruments").at(0);
    if (item.at("state") != "MARKET_DATA_DEGRADED" || item.at("actionable") != false ||
        item.at("confidence_status") != "NOT_CALIBRATED" || item.at("data_quality") != "PARTIAL" ||
        item.at("reason_code") != "FUNDING_DATA_DEGRADED") {
        std::cerr << "C10 partial-data safe-default state test failed\n"; return EXIT_FAILURE;
    }
    auto complete_contract = contract;
    complete_contract["instruments"][0]["funding"][0]["funding_rate"] = 0.0001;
    complete_contract["instruments"][0]["open_interest"][0]["open_interest_value_usd"] = 1000000.0;
    complete_contract["instruments"][0]["availability"]["funding"] = "AVAILABLE";
    complete_contract["instruments"][0]["availability"]["open_interest"] = "AVAILABLE";
    const auto complete_artifact = cfss::build_l2_artifact(complete_contract, now_ms);
    const auto& complete_item = complete_artifact.at("instruments").at(0);
    if (complete_item.at("state") != "MARKET_DATA_DEGRADED" || complete_item.at("actionable") != false ||
        complete_item.at("data_quality") != "PARTIAL" ||
        complete_item.at("reason_code") != "MARKET_REFERENCE_FEDERATION_INCOMPLETE") {
        std::cerr << "C10 incomplete market-reference federation did not fail closed\n"; return EXIT_FAILURE;
    }
    auto stale_funding_contract = complete_contract;
    stale_funding_contract["instruments"][0]["coverage"]["funding_latest_age_ms"] =
        17LL * 60LL * 60LL * 1000LL;
    stale_funding_contract["instruments"][0]["coverage"]["funding_max_age_ms"] =
        16LL * 60LL * 60LL * 1000LL;
    stale_funding_contract["instruments"][0]["coverage"]["funding_freshness_status"] = "STALE";
    const auto stale_funding_artifact = cfss::build_l2_artifact(stale_funding_contract, now_ms);
    if (stale_funding_artifact["instruments"][0]["state"] != "MARKET_DATA_DEGRADED" ||
        stale_funding_artifact["instruments"][0]["reason_code"] != "FUNDING_STALE") {
        std::cerr << "Stale funding data did not fail closed\n"; return EXIT_FAILURE;
    }
    auto stale_oi_contract = complete_contract;
    stale_oi_contract["instruments"][0]["coverage"]["open_interest_latest_age_ms"] =
        4LL * 60LL * 60LL * 1000LL;
    stale_oi_contract["instruments"][0]["coverage"]["open_interest_max_age_ms"] =
        3LL * 60LL * 60LL * 1000LL;
    stale_oi_contract["instruments"][0]["coverage"]["open_interest_freshness_status"] = "STALE";
    const auto stale_oi_artifact = cfss::build_l2_artifact(stale_oi_contract, now_ms);
    if (stale_oi_artifact["instruments"][0]["state"] != "MARKET_DATA_DEGRADED" ||
        stale_oi_artifact["instruments"][0]["reason_code"] != "OPEN_INTEREST_STALE") {
        std::cerr << "Stale open-interest data did not fail closed\n"; return EXIT_FAILURE;
    }
    auto excessive_freshness_cap_contract = complete_contract;
    excessive_freshness_cap_contract["instruments"][0]["coverage"]["funding_max_age_ms"] =
        48LL * 60LL * 60LL * 1000LL;
    const auto excessive_cap_artifact = cfss::build_l2_artifact(excessive_freshness_cap_contract, now_ms);
    if (excessive_cap_artifact["instruments"][0]["state"] != "MARKET_DATA_DEGRADED" ||
        excessive_cap_artifact["instruments"][0]["reason_code"] != "FUNDING_STALE") {
        std::cerr << "Excessive funding freshness cap was not rejected\n"; return EXIT_FAILURE;
    }
    auto unavailable_funding_freshness_contract = complete_contract;
    unavailable_funding_freshness_contract["instruments"][0]["coverage"]["funding_latest_age_ms"] = nullptr;
    unavailable_funding_freshness_contract["instruments"][0]["coverage"]["funding_max_age_ms"] = 0;
    unavailable_funding_freshness_contract["instruments"][0]["coverage"]["funding_freshness_status"] = "UNAVAILABLE";
    const auto unavailable_freshness_artifact =
        cfss::build_l2_artifact(unavailable_funding_freshness_contract, now_ms);
    if (unavailable_freshness_artifact["instruments"][0]["state"] != "MARKET_DATA_DEGRADED" ||
        unavailable_freshness_artifact["instruments"][0]["reason_code"] != "FUNDING_STALE") {
        std::cerr << "Unavailable funding freshness was incorrectly admitted\n"; return EXIT_FAILURE;
    }
    auto duplicate = contract;
    duplicate["instruments"][0]["candles"].push_back(duplicate["instruments"][0]["candles"][0]);
    bool duplicate_rejected = false;
    try { (void)cfss::build_l2_artifact(duplicate, now_ms); }
    catch (const std::invalid_argument&) { duplicate_rejected = true; }
    if (!duplicate_rejected) {
        std::cerr << "Duplicate candle timestamps were not rejected\n"; return EXIT_FAILURE;
    }
    auto open_candle = contract;
    open_candle["instruments"][0]["candles"][0]["closed"] = false;
    bool open_rejected = false;
    try { (void)cfss::build_l2_artifact(open_candle, now_ms); }
    catch (const std::invalid_argument&) { open_rejected = true; }
    if (!open_rejected) {
        std::cerr << "Open candle was not rejected\n"; return EXIT_FAILURE;
    }
    auto not_perpetual = contract;
    not_perpetual["instruments"][0]["contract_type"] = "spot";
    bool identity_rejected = false;
    try { (void)cfss::build_l2_artifact(not_perpetual, now_ms); }
    catch (const std::invalid_argument&) { identity_rejected = true; }
    if (!identity_rejected) {
        std::cerr << "Non-perpetual contract was not rejected\n"; return EXIT_FAILURE;
    }
    auto non_finite = contract;
    non_finite["instruments"][0]["funding"][0]["funding_rate"] =
        std::numeric_limits<double>::infinity();
    bool non_finite_rejected = false;
    try { (void)cfss::build_l2_artifact(non_finite, now_ms); }
    catch (const std::invalid_argument&) { non_finite_rejected = true; }
    if (!non_finite_rejected) {
        std::cerr << "Non-finite funding value was not rejected\n"; return EXIT_FAILURE;
    }
    const nlohmann::json status_artifact = {
        {"artifact_type", "cfss_l2_status_v1"}, {"source_run_id", "run-test-01"},
        {"source_scan_id", "scan-aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
        {"instruments", nlohmann::json::array({
            {{"symbol", "BTC/USDT:USDT"}, {"state", "NO_QUALIFIED_SETUP"}, {"actionable", false}},
            {{"symbol", "ETH/USDT:USDT"}, {"state", "MARKET_DATA_DEGRADED"}, {"actionable", false}}
        })}
    };
    const auto telegram_messages = cfss::telegram::build_status_messages(status_artifact, 20U);
    if (telegram_messages.size() != 1U ||
        telegram_messages[0].find("BTC/USDT:USDT") == std::string::npos ||
        telegram_messages[0].find("این پیام گزارش داده است") == std::string::npos) {
        std::cerr << "Telegram safe status message formatting failed\n"; return EXIT_FAILURE;
    }
    const auto delivered = cfss::telegram::classify_send_response(
        CURLE_OK, 200, R"({"ok":true,"result":{"message_id":77}})", "");
    const auto rate_limited = cfss::telegram::classify_send_response(
        CURLE_OK, 429, R"({"ok":false})", "");
    const auto server_error = cfss::telegram::classify_send_response(
        CURLE_OK, 503, "temporarily unavailable", "");
    const auto rejected = cfss::telegram::classify_send_response(
        CURLE_OK, 400, R"({"ok":false,"description":"bad request"})", "");
    const auto timeout = cfss::telegram::classify_send_response(
        CURLE_OPERATION_TIMEDOUT, 0, "", "timeout");
    const auto malformed = cfss::telegram::classify_send_response(
        CURLE_OK, 200, "not-json", "");
    if (delivered.status != "DELIVERED" || delivered.message_id != 77 ||
        rate_limited.status != "RETRYABLE_FAILURE" ||
        server_error.status != "RETRYABLE_FAILURE" ||
        rejected.status != "PERMANENT_FAILURE" ||
        timeout.status != "DELIVERY_UNKNOWN" ||
        malformed.status != "DELIVERY_UNKNOWN") {
        std::cerr << "Telegram HTTP outcome classification failed\n"; return EXIT_FAILURE;
    }
    if (cfss::telegram::delivery_idempotency_key("scan-abc", 1U) !=
            cfss::telegram::delivery_idempotency_key("scan-abc", 1U) ||
        cfss::telegram::delivery_idempotency_key("scan-abc", 1U) ==
            cfss::telegram::delivery_idempotency_key("scan-def", 1U) ||
        !cfss::telegram::outbox_should_send(nlohmann::json{{"status", "PENDING"}, {"attempts", 0}}) ||
        !cfss::telegram::outbox_should_send(nlohmann::json{{"status", "RETRYABLE_FAILURE"}, {"attempts", 2}}) ||
        cfss::telegram::outbox_should_send(nlohmann::json{{"status", "RETRYABLE_FAILURE"}, {"attempts", 3}}) ||
        cfss::telegram::outbox_should_send(nlohmann::json{{"status", "DELIVERY_UNKNOWN"}, {"attempts", 1}})) {
        std::cerr << "Telegram bounded outbox retry policy failed\n"; return EXIT_FAILURE;
    }
    auto conditional_artifact = status_artifact;
    conditional_artifact["instruments"][0]["state"] = "CONDITIONAL_BUY";
    if (cfss::telegram::build_status_messages(conditional_artifact).empty()) {
        std::cerr << "Conditional C10 status was not delivered as a non-actionable report\n"; return EXIT_FAILURE;
    }
    if (cfss::telegram::reconcile_outbox_status("SENDING") != "DELIVERY_UNKNOWN" ||
        cfss::telegram::reconcile_outbox_status("DELIVERED") != "DELIVERED" ||
        cfss::telegram::reconcile_inbound_status("REPLY_SENDING") != "DELIVERY_UNKNOWN" ||
        cfss::telegram::reconcile_inbound_status("PROCESSED") != "PROCESSED") {
        std::cerr << "Telegram crash-recovery state reconciliation failed\n"; return EXIT_FAILURE;
    }
    if (!cfss::telegram::inbound_duplicate_should_resume_reply("REPLY_PENDING") ||
        cfss::telegram::inbound_duplicate_should_resume_reply("PROCESSED") ||
        cfss::telegram::inbound_duplicate_should_resume_reply("IGNORED_UNKNOWN_COMMAND") ||
        cfss::telegram::inbound_duplicate_should_resume_reply("DELIVERY_UNKNOWN")) {
        std::cerr << "Telegram inbound duplicate replay gate failed\n"; return EXIT_FAILURE;
    }

    const auto inbound_replay_test_dir = std::filesystem::temp_directory_path() /
        ("cfss-inbound-replay-test-" + std::to_string(now_ms));
    std::filesystem::create_directories(inbound_replay_test_dir);
    const auto inbound_replay_state_path = inbound_replay_test_dir / "inbound-state.json";
    auto inbound_replay_state = cfss::telegram::default_inbound_state();
    inbound_replay_state["last_update_id"] = 610176013;
    inbound_replay_state["processed_updates"]["610176013"] = {
        {"status", "PROCESSED"}, {"reply_status", "DELIVERED"},
        {"reply_message_id", 43}, {"reply_text", "controlled /status reply"}
    };
    cfss::telegram::write_json_atomic(inbound_replay_state_path, inbound_replay_state);
    const int inbound_replay_result =
        cfss::telegram::replay_processed_update(inbound_replay_state_path, 610176013);
    const auto inbound_replay_after = cfss::telegram::load_json_or_default(
        inbound_replay_state_path, cfss::telegram::default_inbound_state());
    if (inbound_replay_result != EXIT_SUCCESS ||
        inbound_replay_after["processed_updates"]["610176013"].value("status", std::string{}) != "PROCESSED" ||
        inbound_replay_after["processed_updates"]["610176013"].value("reply_status", std::string{}) != "DELIVERED" ||
        inbound_replay_after["processed_updates"]["610176013"].value("reply_message_id", 0LL) != 43LL) {
        std::cerr << "Telegram exact-update replay generated or allowed a duplicate reply\\n";
        std::filesystem::remove_all(inbound_replay_test_dir);
        return EXIT_FAILURE;
    }
    std::filesystem::remove_all(inbound_replay_test_dir);
    const auto inbound_default = cfss::telegram::default_inbound_state();
    if (inbound_default.value("last_poll_status", std::string{}) != "NEVER_POLLED" ||
        inbound_default.value("poll_count", -1LL) != 0LL ||
        !inbound_default.at("processed_updates").is_object()) {
        std::cerr << "Telegram inbound poll evidence defaults failed\n"; return EXIT_FAILURE;
    }
    if (cfss::telegram::command_reply("/status").empty() ||
        cfss::telegram::command_reply("/help").empty() ||
        !cfss::telegram::command_reply("/unknown").empty()) {
        std::cerr << "Telegram inbound command allowlist failed\n"; return EXIT_FAILURE;
    }

    const auto manifest_test_dir = std::filesystem::temp_directory_path() /
        ("cfss-manifest-test-" + std::to_string(now_ms));
    std::filesystem::create_directories(manifest_test_dir);
    const auto manifest_path = manifest_test_dir / "run-manifest.json";
    const auto outbox_path = manifest_test_dir / "outbox.json";
    nlohmann::json manifest_fixture = {
        {"run_status", "L1_L2_PASS"}, {"telegram_send_status", "NOT_ATTEMPTED"},
        {"telegram_receive_test_status", "NOT_REQUESTED"}, {"telegram_message_ids", nlohmann::json::array()},
        {"telegram_last_update_id", 0}, {"error_summary", nlohmann::json::array()},
        {"retry_summary", {{"telegram_send_attempts", 0}, {"telegram_retry_attempts", 0},
                           {"telegram_inbound_polls", 0}}}
    };
    nlohmann::json outbox_fixture = {{"schema_version", 1}, {"messages", {
        {"scan-abc:status:1", {{"status", "DELIVERED"}, {"attempts", 1}, {"telegram_message_id", 77}}}
    }}};
    cfss::telegram::write_json_atomic(manifest_path, manifest_fixture);
    cfss::telegram::write_json_atomic(outbox_path, outbox_fixture);
    cfss::telegram::record_outbound_manifest(manifest_path, outbox_path, "scan-abc");
    auto updated_manifest = cfss::telegram::load_json_or_default(manifest_path, nlohmann::json::object());
    if (updated_manifest.value("telegram_send_status", std::string{}) != "DELIVERED" ||
        updated_manifest.value("run_status", std::string{}) != "L1_L2_L3_PASS" ||
        updated_manifest.at("telegram_message_ids").size() != 1U ||
        updated_manifest.at("telegram_message_ids")[0] != 77) {
        std::cerr << "Telegram outbound run-manifest update failed\n";
        std::filesystem::remove_all(manifest_test_dir); return EXIT_FAILURE;
    }
    nlohmann::json inbound_fixture = {
        {"schema_version", 1}, {"last_update_id", 6}, {"poll_count", 3},
        {"processed_updates", {{"6", {{"status", "PROCESSED"}}}}}
    };
    const auto inbound_path = manifest_test_dir / "inbound.json";
    cfss::telegram::write_json_atomic(inbound_path, inbound_fixture);
    cfss::telegram::record_inbound_manifest(manifest_path, inbound_path, 5, EXIT_SUCCESS);
    updated_manifest = cfss::telegram::load_json_or_default(manifest_path, nlohmann::json::object());
    if (updated_manifest.value("telegram_receive_test_status", std::string{}) != "RECEIVED_PROCESSED" ||
        updated_manifest.value("run_status", std::string{}) != "STAGE1_CONTROLLED_ACCEPTANCE_PASS" ||
        updated_manifest.value("telegram_last_update_id", 0LL) != 6LL ||
        updated_manifest.at("retry_summary").value("telegram_inbound_polls", 0LL) != 3LL) {
        std::cerr << "Telegram inbound run-manifest update failed\n";
        std::filesystem::remove_all(manifest_test_dir); return EXIT_FAILURE;
    }
    inbound_fixture["last_update_id"] = 6;
    inbound_fixture["processed_updates"] = nlohmann::json::object();
    cfss::telegram::write_json_atomic(inbound_path, inbound_fixture);
    cfss::telegram::record_inbound_manifest(manifest_path, inbound_path, 6, EXIT_SUCCESS);
    updated_manifest = cfss::telegram::load_json_or_default(manifest_path, nlohmann::json::object());
    if (updated_manifest.value("telegram_receive_test_status", std::string{}) != "RECEIVED_PROCESSED") {
        std::cerr << "Successful inbound proof was lost on a subsequent empty poll\n";
        std::filesystem::remove_all(manifest_test_dir); return EXIT_FAILURE;
    }
    std::filesystem::remove_all(manifest_test_dir);
    auto actionable_artifact = status_artifact;
    actionable_artifact["instruments"][0]["state"] = "BUY_NOW";
    actionable_artifact["instruments"][0]["actionable"] = true;
    bool actionable_blocked = false;
    try { (void)cfss::telegram::build_status_messages(actionable_artifact); }
    catch (const std::invalid_argument&) { actionable_blocked = true; }
    if (!actionable_blocked) {
        std::cerr << "Unvalidated actionable Telegram message was not blocked\n"; return EXIT_FAILURE;
    }
    std::cout << "L1/L2 contract, C10 safety and Telegram outbox tests passed\n";
    return EXIT_SUCCESS;
}
