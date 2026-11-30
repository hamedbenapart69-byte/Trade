#include "cfss/provider_federation.hpp"
#include "cfss/universe_selection.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <filesystem>
#include <fstream>

using cfss::federation::json;

int main() {
    const json owner_assets = json::array({
        {{"canonical_id","cfss:asset:BTC"},{"canonical_name","Bitcoin"},{"base_symbol","BTC"},{"symbol","BTCUSDT"},{"quote_symbol","USDT"}},
        {{"canonical_id","cfss:asset:ETH"},{"canonical_name","Ethereum"},{"base_symbol","ETH"},{"symbol","ETHUSDT"},{"quote_symbol","USDT"}},
        {{"canonical_id","cfss:asset:SOL"},{"canonical_name","Solana"},{"base_symbol","SOL"},{"symbol","SOLUSDT"},{"quote_symbol","USDT"}},
        {{"canonical_id","cfss:asset:BNB"},{"canonical_name","BNB"},{"base_symbol","BNB"},{"symbol","BNBUSDT"},{"quote_symbol","USDT"}},
        {{"canonical_id","cfss:asset:XRP"},{"canonical_name","XRP"},{"base_symbol","XRP"},{"symbol","XRPUSDT"},{"quote_symbol","USDT"}},
        {{"canonical_id","cfss:asset:DOGE"},{"canonical_name","Dogecoin"},{"base_symbol","DOGE"},{"symbol","DOGEUSDT"},{"quote_symbol","USDT"}},
        {{"canonical_id","cfss:asset:ADA"},{"canonical_name","Cardano"},{"base_symbol","ADA"},{"symbol","ADAUSDT"},{"quote_symbol","USDT"}},
        {{"canonical_id","cfss:asset:LINK"},{"canonical_name","Chainlink"},{"base_symbol","LINK"},{"symbol","LINKUSDT"},{"quote_symbol","USDT"}},
        {{"canonical_id","cfss:asset:AVAX"},{"canonical_name","Avalanche"},{"base_symbol","AVAX"},{"symbol","AVAXUSDT"},{"quote_symbol","USDT"}}
    });
    const json owner_exclusions = json::array({
        "No symbols outside the nine owner-approved assets are included.",
        "No market-cap ranking, liquidity ranking, or claim of top-nine market position is asserted.",
        "This is a fixed owner-approved universe; future additions or removals require a new owner-approved version."
    });
    const json owner_evidence = {
        {"schema_version","1.0.0"},
        {"artifact_type","cfss_owner_universe_selection_evidence_v1"},
        {"selection_rules_version","OWNER_APPROVED_FIXED_NINE_V1"},
        {"selection_basis","OWNER_SELECTED_FIXED_LIST"},
        {"ranking_claim","NONE"},
        {"owner_approval_reference","OWNER_INSTRUCTION_2026-11-28"},
        {"frozen_at_utc","2026-11-30T08:14:52Z"},
        {"assets",owner_assets},
        {"exclusions",owner_exclusions},
        {"rationale","Owner-approved fixed list; no dynamic ranking is claimed."}
    };
    const std::string owner_evidence_raw = owner_evidence.dump(2) + "\n";
    const auto owner_evidence_hash = cfss::sha256_hex(owner_evidence_raw);
    const auto owner_evidence_path =
        std::filesystem::temp_directory_path() / "cfss-owner-universe-freeze-test.json";
    {
        std::ofstream output(owner_evidence_path, std::ios::binary | std::ios::trunc);
        output << owner_evidence_raw;
    }
    const json owner_manifest = {
        {"assets",owner_assets},
        {"selection_freeze",{
            {"status","FROZEN"},
            {"selection_timestamp_utc","2026-11-30T08:14:52Z"},
            {"selection_rules_version","OWNER_APPROVED_FIXED_NINE_V1"},
            {"source_snapshot_hashes",json::array({owner_evidence_hash})},
            {"exclusions",owner_exclusions},
            {"owner_approval_reference","OWNER_INSTRUCTION_2026-11-28"}
        }}
    };
    const auto freeze_check =
        cfss::universe::verify_owner_approved_fixed_nine(owner_manifest, owner_evidence_path);
    auto tampered_manifest = owner_manifest;
    tampered_manifest["selection_freeze"]["source_snapshot_hashes"][0] = std::string(64U, '0');
    const auto tampered_check =
        cfss::universe::verify_owner_approved_fixed_nine(tampered_manifest, owner_evidence_path);
    std::filesystem::remove(owner_evidence_path);
    if (!freeze_check.verified || freeze_check.reason != "OWNER_APPROVED_FIXED_NINE_VERIFIED" ||
        freeze_check.evidence_sha256 != owner_evidence_hash || tampered_check.verified) {
        std::cerr << "Owner universe selection evidence hash verification failed\n";
        return EXIT_FAILURE;
    }

    const json optional_policy = {{"providers", {
        {"coinmarketcap", {{"enabled", false}}},
        {"coinranking", {{"enabled", false}}},
        {"coinpaprika", {{"enabled", true}, {"production_eligible", true}, {"license_status", "PERSONAL_USE_ONLY"}, {"regional_eligibility_status", "REVIEWED_NO_EXPLICIT_EXCLUSION"}}},
        {"missing_eligibility", {{"enabled", true}}},
        {"unverified_region", {{"enabled", true}, {"production_eligible", true}, {"license_status", "PERSONAL_USE_ONLY"}, {"regional_eligibility_status", "UNVERIFIED"}}},
        {"missing_region", {{"enabled", true}, {"production_eligible", true}, {"license_status", "PERSONAL_USE_ONLY"}}},
        {"cryptorank", {{"enabled", false}}},
        {"defillama", {{"enabled", false}, {"production_eligible", false}}},
        {"coinmetrics_community", {{"enabled", true}, {"production_eligible", false}}},
        {"livecoinwatch", {{"enabled", true}, {"production_eligible", false}}}
    }}};
    if (cfss::federation::provider_is_enabled(optional_policy, "coinmarketcap") ||
        cfss::federation::provider_is_enabled(optional_policy, "coinranking") ||
        cfss::federation::provider_is_enabled(optional_policy, "cryptorank") ||
        !cfss::federation::provider_is_enabled(optional_policy, "coinpaprika") ||
        cfss::federation::provider_is_enabled(optional_policy, "defillama") ||
        cfss::federation::provider_is_enabled(optional_policy, "coinmetrics_community") ||
        cfss::federation::provider_is_enabled(optional_policy, "missing_eligibility") ||
        cfss::federation::provider_is_enabled(optional_policy, "livecoinwatch") ||
        cfss::federation::provider_is_enabled(optional_policy, "unverified_region") ||
        cfss::federation::provider_is_enabled(optional_policy, "missing_region")) {
        std::cerr << "Optional provider enablement policy is not independent/fail-closed\\n";
        return EXIT_FAILURE;
    }
    json diagnostic_policy = optional_policy;
    diagnostic_policy["providers"]["coinranking"] = {
        {"enabled", false},
        {"diagnostic_enabled", true},
        {"production_eligible", false},
        {"license_status", "PERSONAL_INTERNAL_USE_FREE_PLAN"},
        {"regional_eligibility_status", "NO_EXPLICIT_COUNTRY_EXCLUSION_FOUND_NOT_LEGAL_CERTIFICATION"},
        {"eligibility_scope", "DIAGNOSTIC_ONLY_PRIVATE_INTERNAL_USE"}
    };
    auto blocked_diagnostic_policy = diagnostic_policy;
    blocked_diagnostic_policy["providers"]["coinranking"]["regional_eligibility_status"] =
        "BLOCKED_BY_PROVIDER_TERMS";
    cfss::federation::ProviderSnapshot diagnostic_snapshot;
    diagnostic_snapshot.provider_id = "coinranking";
    cfss::federation::apply_provider_policy(diagnostic_snapshot, diagnostic_policy);
    if (!cfss::federation::provider_is_diagnostic_enabled(diagnostic_policy, "coinranking") ||
        !cfss::federation::provider_should_probe(diagnostic_policy, "coinranking") ||
        cfss::federation::provider_is_enabled(diagnostic_policy, "coinranking") ||
        diagnostic_snapshot.production_eligible ||
        cfss::federation::provider_is_diagnostic_enabled(blocked_diagnostic_policy, "coinranking") ||
        cfss::federation::provider_should_probe(optional_policy, "coinranking")) {
        std::cerr << "Diagnostic probing must remain separate from production eligibility and fail closed on explicit blocks\\n";
        return EXIT_FAILURE;
    }
    const auto disabled = cfss::federation::disabled_provider_snapshot("coinranking", optional_policy);
    const auto disabled_defillama = cfss::federation::disabled_provider_snapshot("defillama", optional_policy);
    const auto disabled_coinmetrics = cfss::federation::disabled_provider_snapshot("coinmetrics_community", optional_policy);
    const auto disabled_livecoinwatch = cfss::federation::disabled_provider_snapshot("livecoinwatch", optional_policy);
    auto unresolved_region_snapshot = cfss::federation::disabled_provider_snapshot("unverified_region", optional_policy);
    cfss::federation::apply_provider_policy(unresolved_region_snapshot, optional_policy);
    if (disabled.status != "DISABLED_BY_POLICY" || disabled.endpoint_used != "no_request_issued" ||
        disabled_defillama.status != "DISABLED_BY_POLICY" ||
        disabled_defillama.endpoint_used != "no_request_issued" ||
        disabled_defillama.http_status != 0 || disabled_defillama.request_attempts != 0 ||
        disabled_coinmetrics.status != "DISABLED_BY_POLICY" ||
        disabled_coinmetrics.endpoint_used != "no_request_issued" ||
        disabled_coinmetrics.http_status != 0 || disabled_coinmetrics.request_attempts != 0 ||
        disabled_livecoinwatch.status != "DISABLED_BY_POLICY" ||
        disabled_livecoinwatch.endpoint_used != "no_request_issued" ||
        disabled_livecoinwatch.http_status != 0 || disabled_livecoinwatch.request_attempts != 0 ||
        unresolved_region_snapshot.production_eligible) {
        std::cerr << "Disabled providers must not issue requests\\n";
        return EXIT_FAILURE;
    }
    const auto quota = cfss::federation::coinranking_quota_budget();
    if (quota.value("monthly_free_call_limit", std::int64_t{0}) != 5000LL ||
        quota.value("worst_case_monthly_calls", std::int64_t{0}) != 3720LL ||
        quota.value("remaining_monthly_headroom", std::int64_t{0}) != 1280LL ||
        !quota.value("within_free_quota", false)) {
        std::cerr << "Coinranking worst-case quota budget is not within the published free limit\n";
        return EXIT_FAILURE;
    }
    cfss::federation::ProviderSnapshot quota_snapshot;
    quota_snapshot.provider_id = "coinranking";
    const auto quota_health = cfss::federation::snapshot_health_to_json(quota_snapshot);
    if (!quota_health.contains("quota_budget") ||
        quota_health.at("quota_budget").value("worst_case_monthly_calls", std::int64_t{0}) != 3720LL) {
        std::cerr << "Coinranking quota budget is missing from provider health evidence\n";
        return EXIT_FAILURE;
    }
    const json cmc_fixture = {
        {"data", json::array({
            {
                {"id", 1}, {"name", "Bitcoin"}, {"symbol", "BTC"}, {"cmc_rank", 1},
                {"quote", json::array({{
                    {"symbol", "USD"}, {"price", 100000.0}, {"market_cap", 2000000000000.0},
                    {"volume_24h", 30000000000.0}, {"last_updated", "2026-11-27T00:00:00.000Z"}
                }})}
            },
            {
                {"id", 1027}, {"name", "Ethereum"}, {"symbol", "ETH"}, {"cmc_rank", 2},
                {"quote", json::array({{
                    {"symbol", "USD"}, {"price", "3000.0"}, {"market_cap", "360000000000.0"},
                    {"volume_24h", "12000000000.0"}, {"last_updated", "2026-11-27T00:00:00.000Z"}
                }})}
            }
        })}
    };

    const json paprika_fixture = json::array({
        {
            {"id", "btc-bitcoin"}, {"name", "Bitcoin"}, {"symbol", "BTC"}, {"rank", 1},
            {"last_updated", "2026-11-27T00:00:02Z"},
            {"quotes", {{"USD", {
                {"price", 100020.0}, {"market_cap", 2001000000000.0},
                {"volume_24h", 30100000000.0}
            }}}}
        },
        {
            {"id", "eth-ethereum"}, {"name", "Ethereum"}, {"symbol", "ETH"}, {"rank", 2},
            {"last_updated", "2026-11-27T00:00:02Z"},
            {"quotes", {{"USD", {
                {"price", 3001.0}, {"market_cap", 360100000000.0},
                {"volume_24h", 12100000000.0}
            }}}}
        }
    });


    const json cryptorank_fixture = {
        {"status", {{"success", true}, {"usedCredits", 1}}},
        {"data", json::array({
            {{"id", 1}, {"symbol", "BTC"}, {"name", "Bitcoin"}, {"rank", 1},
             {"price", "100030.0"}, {"marketCap", "2000700000000.0"},
             {"volume24h", "30070000000.0"}, {"lastUpdated", 1795737601000LL}},
            {{"id", 1027}, {"symbol", "ETH"}, {"name", "Ethereum"}, {"rank", 2},
             {"price", 3003.0}, {"marketCap", 360300000000.0},
             {"volume24h", 12130000000.0}, {"lastUpdated", 1795737601}}
        })}
    };

    const json gecko_fixture = json::array({
        {
            {"id", "bitcoin"}, {"symbol", "btc"}, {"name", "Bitcoin"}, {"market_cap_rank", 1},
            {"current_price", 100010.0}, {"market_cap", 2000500000000.0},
            {"total_volume", 30050000000.0}, {"last_updated", "2026-11-27T00:00:01Z"}
        },
        {
            {"id", "ethereum"}, {"symbol", "eth"}, {"name", "Ethereum"}, {"market_cap_rank", 2},
            {"current_price", 3002.0}, {"market_cap", 360200000000.0},
            {"total_volume", 12150000000.0}, {"last_updated", "2026-11-27T00:00:01Z"}
        }
    });

    const json cmc_quotes_fixture = {
        {"data", {
            {"1", {
                {"id", 1}, {"name", "Bitcoin"}, {"symbol", "BTC"}, {"cmc_rank", 1},
                {"quote", json::array({{
                    {"symbol", "USD"}, {"price", 100000.0}, {"market_cap", 2000000000000.0},
                    {"volume_24h", 30000000000.0}, {"last_updated", "2026-11-27T00:00:00.000Z"}
                }})}
            }}
        }}
    };

    const json cmc_simple_price_fixture = {
        {"data", json::array({{
            {"id", 1}, {"name", "Bitcoin"}, {"symbol", "BTC"},
            {"quotes", json::array({{
                {"symbol", "USD"}, {"price", 100000.0}, {"market_cap", 2000000000000.0},
                {"volume_24h", 30000000000.0}, {"last_updated", "2026-11-27T00:00:00.000Z"}
            }})}
        }})}
    };

    const auto cmc = cfss::federation::parse_coinmarketcap(cmc_fixture);
    const auto cmc_simple_price = cfss::federation::parse_coinmarketcap(cmc_simple_price_fixture);
    if (cmc_simple_price.size() != 1U || cmc_simple_price[0].provider_asset_id != "1" ||
        cmc_simple_price[0].symbol != "BTC" || cmc_simple_price[0].price_usd != 100000.0) {
        std::cerr << "CoinMarketCap keyless simple-price quotes parsing failed\n";
        return EXIT_FAILURE;
    }
    const auto cmc_quotes = cfss::federation::parse_coinmarketcap(cmc_quotes_fixture);
    if (cmc_quotes.size() != 1U || cmc_quotes[0].provider_asset_id != "1" ||
        cmc_quotes[0].symbol != "BTC") {
        std::cerr << "CoinMarketCap quotes/latest object envelope parsing failed\n";
        return EXIT_FAILURE;
    }
    const json livecoinwatch_fixture = {
        {"code","BTC"},{"name","Bitcoin"},{"rank",1},
        {"history",json::array({
            {{"date",1796025600000LL},{"rate",100000.0},{"cap",2000000000000.0},{"volume",30000000000.0}},
            {{"date",1796025660000LL},{"rate",100100.0},{"cap",2001000000000.0},{"volume",30100000000.0}}
        })}
    };
    const auto livecoinwatch = cfss::federation::parse_livecoinwatch_history(livecoinwatch_fixture,"BTC");
    const auto livecoinwatch_mismatch = cfss::federation::parse_livecoinwatch_history(livecoinwatch_fixture,"ETH");
    if (!livecoinwatch || livecoinwatch_mismatch || livecoinwatch->provider_id != "livecoinwatch" ||
        livecoinwatch->provider_asset_id != "BTC" || livecoinwatch->symbol != "BTC" ||
        livecoinwatch->provider_timestamp_utc.empty() ||
        std::abs(livecoinwatch->price_usd - 100100.0) > 1e-9 ||
        std::abs(livecoinwatch->market_cap_usd - 2001000000000.0) > 1e-3 ||
        std::abs(livecoinwatch->volume_24h_usd - 30100000000.0) > 1e-3) {
        std::cerr << "LiveCoinWatch timestamped history parsing or identity guard failed\\n";
        return EXIT_FAILURE;
    }
    const auto livecoinwatch_unconfigured = cfss::federation::fetch_livecoinwatch(std::string{});
    const auto livecoinwatch_quota = cfss::federation::livecoinwatch_quota_budget();
    if (livecoinwatch_unconfigured.status != "NOT_CONFIGURED" ||
        livecoinwatch_unconfigured.http_status != 0 || livecoinwatch_unconfigured.request_attempts != 0 ||
        !livecoinwatch_quota.value("within_daily_free_quota", false) ||
        livecoinwatch_quota.value("worst_case_daily_credits", std::int64_t{0}) != 108) {
        std::cerr << "LiveCoinWatch missing-key fail-closed behavior or quota budget failed\\n";
        return EXIT_FAILURE;
    }
    const auto paprika = cfss::federation::parse_coinpaprika(paprika_fixture);
    const auto cryptorank = cfss::federation::parse_cryptorank(cryptorank_fixture);
    const auto gecko = cfss::federation::parse_coingecko(gecko_fixture);
    if (cmc.size() != 2U || paprika.size() != 2U ||
        cryptorank.size() != 2U || gecko.size() != 2U) {
        std::cerr << "provider fixture parsing count failed\n";
        return EXIT_FAILURE;
    }
    if (cmc[0].provider_id != "coinmarketcap" || cmc[0].provider_asset_id != "1" ||
        cmc[0].symbol != "BTC" || std::abs(cmc[1].price_usd - 3000.0) > 1e-9) {
        std::cerr << "CoinMarketCap normalization failed\n";
        return EXIT_FAILURE;
    }
    if (paprika[0].provider_id != "coinpaprika" || paprika[0].provider_asset_id != "btc-bitcoin" ||
        paprika[0].symbol != "BTC" || std::abs(paprika[1].volume_24h_usd - 12100000000.0) > 1e-3) {
        std::cerr << "CoinPaprika normalization failed\n";
        return EXIT_FAILURE;
    }
    if (cryptorank[0].provider_id != "cryptorank" || cryptorank[0].provider_asset_id != "1" ||
        cryptorank[0].symbol != "BTC" || cryptorank[0].provider_timestamp_utc != "2026-11-27T00:00:01Z" ||
        std::abs(cryptorank[1].market_cap_usd - 360300000000.0) > 1e-3) {
        std::cerr << "CryptoRank v2 market data normalization failed\n";
        return EXIT_FAILURE;
    }
    const auto cryptorank_unconfigured = cfss::federation::fetch_cryptorank(std::string{});
    if (cryptorank_unconfigured.status != "NOT_CONFIGURED" ||
        cryptorank_unconfigured.http_status != 0 ||
        cryptorank_unconfigured.request_attempts != 0 ||
        cryptorank_unconfigured.error != "cryptorank_api_key_missing") {
        std::cerr << "CryptoRank missing-key fail-closed behavior failed\n";
        return EXIT_FAILURE;
    }
    const auto cryptorank_quota = cfss::federation::cryptorank_quota_budget();
    if (!cryptorank_quota.value("within_daily_free_quota", false) ||
        !cryptorank_quota.value("within_monthly_free_quota", false) ||
        cryptorank_quota.value("worst_case_monthly_calls", std::int64_t{0}) != 372) {
        std::cerr << "CryptoRank Sandbox quota budget is not within published free limits\n";
        return EXIT_FAILURE;
    }

    cfss::federation::ProviderSnapshot cmc_snapshot{
        "coinmarketcap", "LIVE_RESPONSE_PARSED", "2026-11-27T00:00:03Z", 200, "", "listings_latest", "NOT_TESTED", "NOT_VERIFIED", 1, cmc
    };
    if (gecko[0].provider_id != "coingecko" || gecko[0].provider_asset_id != "bitcoin" ||
        gecko[0].symbol != "BTC" || std::abs(gecko[1].price_usd - 3002.0) > 1e-9) {
        std::cerr << "CoinGecko normalization failed\n";
        return EXIT_FAILURE;
    }
    const auto disabled_gecko = cfss::federation::fetch_coingecko();
    if (disabled_gecko.status != "DISABLED_BY_PROVIDER_TERMS" ||
        disabled_gecko.license_status != "EXCLUDED_COUNTRY_TERMS" ||
        disabled_gecko.http_status != 0 || disabled_gecko.request_attempts != 0 ||
        disabled_gecko.endpoint_used != "disabled_without_request" ||
        !disabled_gecko.tickers.empty()) {
        std::cerr << "CoinGecko provider-terms fail-closed guard failed\\n";
        return EXIT_FAILURE;
    }
    cfss::federation::ProviderSnapshot gecko_snapshot{
        "coingecko", "LIVE_RESPONSE_PARSED", "2026-11-27T00:00:03Z", 200, "", "coins_markets", "NOT_TESTED", "NOT_VERIFIED", 1, gecko
    };
    cfss::federation::ProviderSnapshot paprika_snapshot{
        "coinpaprika", "LIVE_RESPONSE_PARSED", "2026-11-27T00:00:03Z", 200, "", "tickers", "NOT_TESTED", "NOT_VERIFIED", 1, paprika
    };
    const auto references = cfss::federation::compare_candidate_references(
        cmc_snapshot, paprika_snapshot,
        {
            {"cfss:asset:BTC", "BTC", "1", "bitcoin", "btc-bitcoin"},
            {"ethereum", "ETH", "1027", "ethereum", "eth-ethereum"},
            {"solana", "SOL", "5426", "solana", "sol-solana"}
        }
    );
    if (references.size() != 3U ||
        references[0].classification != "TWO_SOURCE_IDENTITY_MATCHED" ||
        references[1].classification != "TWO_SOURCE_IDENTITY_MATCHED" ||
        references[2].classification != "UNAVAILABLE") {
        std::cerr << "provider identity matching/classification failed\n";
        return EXIT_FAILURE;
    }
    if (!(references[0].price_difference_bps > 0.0 &&
          references[0].price_difference_bps < 10.0)) {
        std::cerr << "cross-provider price discrepancy calculation failed\n";
        return EXIT_FAILURE;
    }

    auto paprika_missing = paprika_snapshot;
    paprika_missing.tickers.erase(paprika_missing.tickers.begin());
    const auto single = cfss::federation::compare_candidate_references(
        cmc_snapshot, paprika_missing, {{"bitcoin", "BTC", "1", "bitcoin", "btc-bitcoin"}});
    if (single.size() != 1U || single[0].classification != "ONE_SOURCE_IDENTITY_MATCHED") {
        std::cerr << "single-source honesty classification failed\n";
        return EXIT_FAILURE;
    }

    const auto cmc_gecko = cfss::federation::compare_cmc_coingecko_references(
        cmc_snapshot, gecko_snapshot,
        {
            {"bitcoin", "BTC", "1", "bitcoin", "btc-bitcoin"},
            {"ethereum", "ETH", "1027", "ethereum", "eth-ethereum"},
            {"solana", "SOL", "5426", "solana", "sol-solana"}
        }
    );
    if (cmc_gecko.size() != 3U ||
        cmc_gecko[0].classification != "TWO_SOURCE_IDENTITY_MATCHED" ||
        cmc_gecko[0].coingecko_price_usd != 100010.0 ||
        cmc_gecko[2].classification != "UNAVAILABLE") {
        std::cerr << "CoinMarketCap/CoinGecko independent reference comparison failed\n";
        return EXIT_FAILURE;
    }

    const json coinranking_detail_fixture = {
        {"data", {{"coin", {
            {"uuid", "Qwsogvtv82FCd"},
            {"symbol", "BTC"}, {"name", "Bitcoin"}, {"rank", 1},
            {"price", "100020.0"}, {"marketCap", "2000600000000.0"},
            {"24hVolume", "30060000000.0"}, {"priceAt", 1795737601}
        }}}}
    };
    const auto coinranking_ticker =
        cfss::federation::parse_coinranking_coin_detail(coinranking_detail_fixture);
    if (!coinranking_ticker || coinranking_ticker->provider_asset_id != "Qwsogvtv82FCd" ||
        !coinranking_ticker->external_asset_id.empty() ||
        coinranking_ticker->provider_timestamp_utc != "2026-11-27T00:00:01Z") {
        std::cerr << "Coinranking detail parsing without a CMC-ID dependency failed\n";
        return EXIT_FAILURE;
    }
    cfss::federation::ProviderSnapshot ranking_snapshot{
        "coinranking", "LIVE_RESPONSE_PARSED", "2026-11-27T00:00:03Z", 200, "",
        "coins+coin_details", "NOT_TESTED", "PERSONAL_INTERNAL_USE_FREE_PLAN", 10,
        {*coinranking_ticker}
    };
    const auto ranking_paprika = cfss::federation::compare_coinranking_coinpaprika_references(
        ranking_snapshot, paprika_snapshot,
        {
            {"bitcoin", "BTC", "", "bitcoin", "btc-bitcoin", "Bitcoin"},
            {"ethereum", "ETH", "", "ethereum", "eth-ethereum", "Ethereum"},
            {"solana", "SOL", "", "solana", "sol-solana", "Solana"}
        }
    );
    if (ranking_paprika.size() != 3U ||
        ranking_paprika[0].classification != "TWO_SOURCE_IDENTITY_MATCHED" ||
        ranking_paprika[0].coinranking_price_usd != 100020.0 ||
        ranking_paprika[1].classification != "ONE_SOURCE_IDENTITY_MATCHED" ||
        ranking_paprika[2].classification != "UNAVAILABLE") {
        std::cerr << "Coinranking/CoinPaprika independent comparison failed\n";
        return EXIT_FAILURE;
    }
    auto ranking_freshness = ranking_snapshot;
    cfss::federation::evaluate_snapshot_freshness(
        ranking_freshness, {{"bitcoin", "BTC", "", "bitcoin", "btc-bitcoin", "Bitcoin"}},
        1795737603000LL, 900000LL);
    if (ranking_freshness.freshness_status != "FRESH") {
        std::cerr << "Coinranking priceAt freshness validation failed\n";
        return EXIT_FAILURE;
    }

    const auto gecko_paprika = cfss::federation::compare_coingecko_coinpaprika_references(
        gecko_snapshot, paprika_snapshot,
        {
            {"bitcoin", "BTC", "1", "bitcoin", "btc-bitcoin"},
            {"ethereum", "ETH", "1027", "ethereum", "eth-ethereum"},
            {"solana", "SOL", "5426", "solana", "sol-solana"}
        }
    );
    if (gecko_paprika.size() != 3U ||
        gecko_paprika[0].classification != "TWO_SOURCE_IDENTITY_MATCHED" ||
        gecko_paprika[0].coingecko_price_usd != 100010.0 ||
        gecko_paprika[2].classification != "UNAVAILABLE") {
        std::cerr << "CoinGecko/CoinPaprika independent fallback comparison failed\n";
        return EXIT_FAILURE;
    }

    const auto timestamp_ms = cfss::federation::parse_utc_iso_ms("2026-11-27T00:00:01Z");
    if (!timestamp_ms || *timestamp_ms != 1795737601000LL) {
        std::cerr << "ISO-8601 provider timestamp parsing failed\n";
        return EXIT_FAILURE;
    }
    auto gecko_freshness = gecko_snapshot;
    cfss::federation::evaluate_snapshot_freshness(
        gecko_freshness,
        {{"bitcoin", "BTC", "1", "bitcoin", "btc-bitcoin"},
         {"ethereum", "ETH", "1027", "ethereum", "eth-ethereum"}},
        1795737603000LL, 900000LL);
    if (gecko_freshness.freshness_status != "FRESH") {
        std::cerr << "fresh provider snapshot was not accepted\n";
        return EXIT_FAILURE;
    }
    cfss::federation::evaluate_snapshot_freshness(
        gecko_freshness,
        {{"bitcoin", "BTC", "1", "bitcoin", "btc-bitcoin"},
         {"ethereum", "ETH", "1027", "ethereum", "eth-ethereum"}},
        1795741203000LL, 900000LL);
    if (gecko_freshness.freshness_status != "STALE") {
        std::cerr << "stale provider snapshot was not rejected\n";
        return EXIT_FAILURE;
    }

    bool invalid_cmc_rejected = false;
    try {
        (void)cfss::federation::parse_coinmarketcap(json::array());
    } catch (const std::invalid_argument&) {
        invalid_cmc_rejected = true;
    }
    bool invalid_paprika_rejected = false;
    try {
        (void)cfss::federation::parse_coinpaprika(json::object());
    } catch (const std::invalid_argument&) {
        invalid_paprika_rejected = true;
    }
    if (!invalid_cmc_rejected || !invalid_paprika_rejected) {
        std::cerr << "invalid provider response shape was not rejected\n";
        return EXIT_FAILURE;
    }

    cfss::federation::ProviderCapabilityRegistry registry;
    registry.add({"coinmarketcap", "price", "SPOT_REFERENCE", "USD/asset", "USD",
                   {"BTC", "ETH"}, 900000, 365, "COMPATIBLE", "REACHABLE", true, "CONFIRMED", "PRIVATE_PERSONAL_USE"});
    registry.add({"coingecko", "price", "SPOT_REFERENCE", "USD/asset", "USD",
                   {"BTC", "ETH"}, 900000, 365, "COMPATIBLE", "REACHABLE", true, "CONFIRMED", "PRIVATE_PERSONAL_USE"});
    registry.add({"venue-x", "open_interest", "PERPETUAL", "contracts", "USDT",
                   {"BTC"}, 10800000, 30, "COMPATIBLE", "REACHABLE", true, "CONFIRMED", "PRIVATE_PERSONAL_USE"});
    const auto spot_sources = registry.eligible("price", "SPOT_REFERENCE", "BTC");
    const auto oi_sources = registry.eligible("open_interest", "PERPETUAL", "BTC");
    const auto unsupported_sources = registry.eligible("open_interest", "SPOT_REFERENCE", "BTC");
    if (spot_sources.size() != 2U || oi_sources.size() != 1U || !unsupported_sources.empty()) {
        std::cerr << "field-level provider capability routing failed\n";
        return EXIT_FAILURE;
    }

    const std::vector<cfss::federation::AssetIdentity> one_asset{
        {"bitcoin", "BTC", "1", "bitcoin", "btc-bitcoin", "Bitcoin"}
    };
    const auto fresh_timestamp = cfss::federation::utc_now_iso();
    const json coinmetrics_fixture = {{"data", json::array({
        {{"asset", "btc"}, {"time", fresh_timestamp}, {"ReferenceRateUSD", "100000.0"}},
        {{"asset", "eth"}, {"time", fresh_timestamp}, {"ReferenceRateUSD", "3000.0"}},
        {{"asset", "sol"}, {"time", fresh_timestamp}, {"ReferenceRateUSD", "150.0"}},
        {{"asset", "bnb"}, {"time", fresh_timestamp}, {"ReferenceRateUSD", "600.0"}},
        {{"asset", "xrp"}, {"time", fresh_timestamp}, {"ReferenceRateUSD", "2.0"}},
        {{"asset", "doge"}, {"time", fresh_timestamp}, {"ReferenceRateUSD", "0.2"}},
        {{"asset", "ada"}, {"time", fresh_timestamp}, {"ReferenceRateUSD", "0.8"}},
        {{"asset", "link"}, {"time", fresh_timestamp}, {"ReferenceRateUSD", "15.0"}},
        {{"asset", "avax"}, {"time", fresh_timestamp}, {"ReferenceRateUSD", "30.0"}}
    })}};
    const auto coinmetrics = cfss::federation::parse_coinmetrics_community(coinmetrics_fixture);
    if (coinmetrics.size() != 9U || coinmetrics.front().provider_id != "coinmetrics_community" ||
        coinmetrics.front().symbol != "BTC" || coinmetrics.front().price_usd != 100000.0) {
        std::cerr << "Coin Metrics Community ReferenceRateUSD parsing failed\\n";
        return EXIT_FAILURE;
    }
    cfss::federation::ProviderSnapshot coinmetrics_live;
    coinmetrics_live.provider_id = "coinmetrics_community";
    coinmetrics_live.status = "LIVE_RESPONSE_PARSED";
    coinmetrics_live.license_status = "CC_BY_NC_4_0_NONCOMMERCIAL";
    coinmetrics_live.production_eligible = false;
    coinmetrics_live.tickers = coinmetrics;
    const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    cfss::federation::evaluate_snapshot_freshness(
        coinmetrics_live, cfss::federation::candidate_identity_seed(), now_ms, 900000LL);
    if (coinmetrics_live.freshness_status != "FRESH") {
        std::cerr << "Coin Metrics Community nine-asset freshness check failed\\n";
        return EXIT_FAILURE;
    }
    auto partial_coinmetrics = coinmetrics_live;
    partial_coinmetrics.tickers.pop_back();
    cfss::federation::evaluate_snapshot_freshness(
        partial_coinmetrics, cfss::federation::candidate_identity_seed(), now_ms, 900000LL);
    if (partial_coinmetrics.freshness_status != "PARTIAL_COVERAGE") {
        std::cerr << "Coin Metrics Community partial asset coverage was not rejected\\n";
        return EXIT_FAILURE;
    }
    cfss::federation::ProviderSnapshot cmc_live;
    cmc_live.provider_id = "coinmarketcap";
    cmc_live.status = "LIVE_RESPONSE_PARSED";
    cmc_live.freshness_status = "FRESH";
    cmc_live.license_status = "PERSONAL_FREE_BASIC_API_KEY";
    cmc_live.production_eligible = true;
    cmc_live.regional_eligibility_status = "CONFIRMED";
    cmc_live.eligibility_scope = "PRIVATE_PERSONAL_USE";
    cmc_live.tickers.push_back({"coinmarketcap", "1", "BTC", "Bitcoin",
        fresh_timestamp, 100000.0, 2000000000000.0, 30000000000.0, 1, ""});
    cfss::federation::ProviderSnapshot paprika_live;
    paprika_live.provider_id = "coinpaprika";
    paprika_live.status = "LIVE_RESPONSE_PARSED";
    paprika_live.freshness_status = "FRESH";
    paprika_live.license_status = "PERSONAL_USE_ONLY";
    paprika_live.production_eligible = true;
    paprika_live.regional_eligibility_status = "CONFIRMED";
    paprika_live.eligibility_scope = "PRIVATE_PERSONAL_USE";
    paprika_live.tickers.push_back({"coinpaprika", "btc-bitcoin", "BTC", "Bitcoin",
        fresh_timestamp, 100010.0, 2000100000000.0, 30010000000.0, 1, ""});
    cfss::federation::ProviderSnapshot ranking_unavailable;
    ranking_unavailable.provider_id = "coinranking";
    ranking_unavailable.status = "NOT_CONFIGURED";
    ranking_unavailable.freshness_status = "UNAVAILABLE";
    ranking_unavailable.license_status = "PERSONAL_INTERNAL_USE_FREE_PLAN";
    const auto two_source_routes = cfss::federation::build_spot_price_capability_routes(
        one_asset, {{&cmc_live, true}, {&ranking_unavailable, false}, {&paprika_live, true}});
    if (two_source_routes.at("routes").size() != 1U ||
        two_source_routes.at("routes").at(0).value("route_status", std::string{}) != "REAL_MULTI_SOURCE" ||
        two_source_routes.at("routes").at(0).value("eligible_provider_count", std::size_t{0}) != 2U) {
        std::cerr << "two-source field-level spot price routing failed\n";
        return EXIT_FAILURE;
    }
    const auto coinmetrics_research_only_routes = cfss::federation::build_spot_price_capability_routes(
        one_asset, {{&paprika_live, true}, {&coinmetrics_live, coinmetrics_live.production_eligible}});
    if (coinmetrics_research_only_routes.at("routes").at(0).value("route_status", std::string{}) != "REAL_SINGLE_SOURCE" ||
        coinmetrics_research_only_routes.at("routes").at(0).value("eligible_provider_count", std::size_t{0}) != 1U) {
        std::cerr << "Coin Metrics research-only provider was incorrectly counted in production route\\n";
        return EXIT_FAILURE;
    }
    const auto single_source_routes = cfss::federation::build_spot_price_capability_routes(
        one_asset, {{&cmc_live, true}, {&ranking_unavailable, false}, {&paprika_live, false}});
    if (single_source_routes.at("routes").at(0).value("route_status", std::string{}) != "REAL_SINGLE_SOURCE") {
        std::cerr << "single-source route was not distinguished from multi-source consensus\n";
        return EXIT_FAILURE;
    }
    cfss::federation::ProviderSnapshot cryptorank_live;
    cryptorank_live.provider_id = "cryptorank";
    cryptorank_live.status = "LIVE_RESPONSE_PARSED";
    cryptorank_live.freshness_status = "FRESH";
    cryptorank_live.license_status = "CC_BY_NC_SA_4_0_NONCOMMERCIAL";
    cryptorank_live.production_eligible = true; // synthetic route fixture only; policy default remains false.
    cryptorank_live.regional_eligibility_status = "CONFIRMED";
    cryptorank_live.eligibility_scope = "NONCOMMERCIAL_PRIVATE_USE";
    cryptorank_live.tickers.push_back({"cryptorank", "1", "BTC", "Bitcoin",
        fresh_timestamp, 100030.0, 2000700000000.0, 30070000000.0, 1, ""});
    const auto cryptorank_routes = cfss::federation::build_spot_price_capability_routes(
        one_asset, {{&cryptorank_live, true}, {&paprika_live, true}});
    if (cryptorank_routes.at("routes").at(0).value("route_status", std::string{}) != "REAL_MULTI_SOURCE" ||
        cryptorank_routes.at("routes").at(0).value("eligible_provider_count", std::size_t{0}) != 2U) {
        std::cerr << "optional CryptoRank provider capability routing failed\n";
        return EXIT_FAILURE;
    }
    cfss::federation::ProviderSnapshot cryptorank_historical_snapshot;
    cryptorank_historical_snapshot.provider_id = "cryptorank";
    cryptorank_historical_snapshot.status = "LIVE_RESPONSE_PARSED";
    cryptorank_historical_snapshot.tickers = cryptorank;
    auto cryptorank_freshness = cryptorank_historical_snapshot;
    cfss::federation::evaluate_snapshot_freshness(
        cryptorank_freshness, one_asset, 1795737603000LL, 900000LL);
    if (cryptorank_freshness.freshness_status != "FRESH") {
        std::cerr << "CryptoRank identity and timestamp freshness validation failed\n";
        return EXIT_FAILURE;
    }

    const cfss::federation::CanonicalRecord required{
        "bitcoin", "BTC", "venue-a", "BTC-USDT-SWAP", "PERPETUAL", "open_interest",
        1000.0, "contracts", "USDT", "1h", 1795737600000LL, 1795737600000LL,
        1795737605000LL, "VALID", "REAL", "COMPATIBLE"
    };
    auto compatible = required;
    compatible.production_eligible = true;
    compatible.provider_id = "venue-b";
    compatible.provider_instrument_id = "XBTUSDTM";
    if (!cfss::federation::fallback_compatible(required, compatible, 1795737610000LL, 900000LL)) {
        std::cerr << "valid same-field fallback was rejected\n";
        return EXIT_FAILURE;
    }
    auto same_provider = compatible;
    same_provider.provider_id = required.provider_id;
    auto incompatible_scope = compatible;
    incompatible_scope.market_scope = "SPOT";
    auto incompatible_unit = compatible;
    incompatible_unit.unit = "USD";
    auto proxy_fallback = compatible;
    proxy_fallback.data_class = "PROXY";
    auto stale_fallback = compatible;
    stale_fallback.provider_timestamp_ms = 1795730000000LL;
    auto policy_blocked_fallback = compatible;
    policy_blocked_fallback.production_eligible = false;
    if (cfss::federation::fallback_compatible(required, same_provider, 1795737610000LL, 900000LL) ||
        cfss::federation::fallback_compatible(required, incompatible_scope, 1795737610000LL, 900000LL) ||
        cfss::federation::fallback_compatible(required, incompatible_unit, 1795737610000LL, 900000LL) ||
        cfss::federation::fallback_compatible(required, proxy_fallback, 1795737610000LL, 900000LL) ||
        cfss::federation::fallback_compatible(required, stale_fallback, 1795737610000LL, 900000LL) ||
        cfss::federation::fallback_compatible(required, policy_blocked_fallback, 1795737610000LL, 900000LL)) {
        std::cerr << "incompatible or proxy fallback was accepted\n";
        return EXIT_FAILURE;
    }

    std::cout << "PROVIDER_FEDERATION_CONTRACT_TESTS_PASS\n";
    return EXIT_SUCCESS;
}
