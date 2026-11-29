#pragma once
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <set>
#include <string>
#include <string_view>
#include <unordered_set>

namespace cfss {
inline void require_string(const nlohmann::json& object, const char* key) {
    if (!object.contains(key) || !object.at(key).is_string() || object.at(key).get<std::string>().empty())
        throw std::invalid_argument(std::string("contract_field_invalid:") + key);
}
inline double require_finite_number(const nlohmann::json& value, std::string_view field,
                                    bool positive = false, bool non_negative = false) {
    if (!value.is_number()) throw std::invalid_argument("contract_numeric_field_invalid:" + std::string(field));
    const double number = value.get<double>();
    if (!std::isfinite(number) || (positive && number <= 0.0) || (non_negative && number < 0.0))
        throw std::invalid_argument("contract_numeric_field_out_of_range:" + std::string(field));
    return number;
}
inline void validate_nullable_number(const nlohmann::json& value, std::string_view field,
                                     bool positive = false) {
    if (!value.is_null()) (void)require_finite_number(value, field, positive);
}
inline void validate_time_series(
    const nlohmann::json& rows, const char* field, std::int64_t now_ms,
    std::initializer_list<const char*> unique_fields = {}) {
    if (!rows.is_array()) throw std::invalid_argument(std::string("contract_series_not_array:") + field);
    std::int64_t previous = 0;
    std::string previous_key;
    bool first = true;
    for (const auto& row : rows) {
        if (!row.is_object() || !row.contains("timestamp_ms") || !row.at("timestamp_ms").is_number_integer())
            throw std::invalid_argument(std::string("contract_timestamp_invalid:") + field);
        const auto timestamp = row.at("timestamp_ms").get<std::int64_t>();
        std::string key;
        for (const auto* unique_field : unique_fields) {
            key += row.contains(unique_field) && row.at(unique_field).is_string()
                ? row.at(unique_field).get<std::string>() : "";
            key.push_back('\x1f');
        }
        const bool duplicate_or_out_of_order = !first &&
            (timestamp < previous ||
             (timestamp == previous && (unique_fields.size() == 0U || key <= previous_key)));
        if (timestamp <= 0 || duplicate_or_out_of_order)
            throw std::invalid_argument(std::string("contract_timestamp_or_composite_key_not_increasing:") + field);
        if (timestamp > now_ms)
            throw std::invalid_argument(std::string("contract_future_timestamp:") + field);
        previous = timestamp;
        previous_key = std::move(key);
        first = false;
    }
}
inline std::pair<bool, std::string> futures_provider_policy_status(
    const nlohmann::json& market_reference, const std::string& provider_id) {
    if (!market_reference.is_object() ||
        !market_reference.contains("futures_venue_eligibility") ||
        !market_reference.at("futures_venue_eligibility").is_array())
        return {false, "provider_eligibility_policy_missing"};
    for (const auto& row : market_reference.at("futures_venue_eligibility")) {
        if (!row.is_object() || row.value("provider_id", std::string{}) != provider_id) continue;
        if (row.value("production_eligible", false))
            return {true, "provider_policy_allows_production"};
        return {false, row.value("reason", std::string{"provider_policy_blocks_production"})};
    }
    return {false, "provider_not_present_in_eligibility_policy"};
}

inline nlohmann::json build_l2_artifact(const nlohmann::json& contract, std::int64_t now_ms) {
    if (!contract.is_object() || !contract.contains("schema_version") || contract.at("schema_version") != "1.2.0")
        throw std::invalid_argument("unsupported_l1_contract_schema_version");
    require_string(contract, "run_id");
    require_string(contract, "scan_id");
    require_string(contract, "acquired_at_utc");
    if (!contract.contains("window") || !contract.at("window").is_object() ||
        contract.at("window").value("timeframe", std::string{}) != "1h" ||
        !contract.at("window").contains("start_ms") || !contract.at("window").at("start_ms").is_number_integer() ||
        !contract.at("window").contains("end_ms") || !contract.at("window").at("end_ms").is_number_integer())
        throw std::invalid_argument("contract_window_invalid");
    const auto window_start = contract.at("window").at("start_ms").get<std::int64_t>();
    const auto window_end = contract.at("window").at("end_ms").get<std::int64_t>();
    if (window_start <= 0 || window_end < window_start || window_end > now_ms)
        throw std::invalid_argument("contract_window_out_of_range");
    if (!contract.contains("provider") || !contract.at("provider").is_object())
        throw std::invalid_argument("contract_provider_missing");
    std::unordered_set<std::string> verified_crypto_symbols;
    if (!contract.contains("crypto_universe") || !contract.at("crypto_universe").is_object())
        throw std::invalid_argument("crypto_universe_contract_missing");
    {
        const auto& crypto_universe = contract.at("crypto_universe");
        const std::string universe_freeze_status =
            crypto_universe.value("selection_freeze_status", std::string{});
        if (!crypto_universe.is_object() ||
            crypto_universe.value("artifact_type", std::string{}) != "cfss_crypto_universe_v1" ||
            crypto_universe.value("status", std::string{}) != "OWNER_MANIFEST_VERIFIED" ||
            crypto_universe.value("provider_id", std::string{}) != "owner_manifest" ||
            crypto_universe.value("source_endpoint", std::string{}) != "config/universe.json" ||
            crypto_universe.value("freshness_status", std::string{}) != "OWNER_CONFIG" ||
            crypto_universe.value("manifest_path", std::string{}) != "config/universe.json" ||
            crypto_universe.value("manifest_sha256", std::string{}).size() != 64U ||
            (universe_freeze_status != "NOT_VERIFIED" && universe_freeze_status != "FROZEN") ||
            !crypto_universe.contains("manifest_loaded_at_ms") ||
            !crypto_universe.at("manifest_loaded_at_ms").is_number_integer() ||
            !crypto_universe.contains("symbols") || !crypto_universe.at("symbols").is_array() ||
            crypto_universe.at("symbols").size() != 9U ||
            crypto_universe.value("canonical_id_namespace", std::string{}) != "cfss:asset" ||
            !crypto_universe.contains("assets") || !crypto_universe.at("assets").is_array() ||
            crypto_universe.at("assets").size() != 9U ||
            !crypto_universe.contains("selection_freeze") || !crypto_universe.at("selection_freeze").is_object() ||
            crypto_universe.at("selection_freeze").value("status", std::string{}) != universe_freeze_status)
            throw std::invalid_argument("owner_production_universe_manifest_invalid");
        for (const auto& symbol : crypto_universe.at("symbols")) {
            if (!symbol.is_string() || symbol.get<std::string>().empty() ||
                !verified_crypto_symbols.insert(symbol.get<std::string>()).second)
                throw std::invalid_argument("crypto_universe_symbol_invalid_or_duplicate");
        }
        if (verified_crypto_symbols.size() != 9U || !verified_crypto_symbols.contains("BTC"))
            throw std::invalid_argument("owner_production_universe_not_exact_nine_assets");
        std::set<std::string> canonical_ids;
        std::set<std::string> canonical_bases;
        for (const auto& asset : crypto_universe.at("assets")) {
            if (!asset.is_object()) throw std::invalid_argument("owner_manifest_asset_not_object");
            const auto canonical_id = asset.value("canonical_id", std::string{});
            const auto base = asset.value("base_symbol", std::string{});
            const auto symbol = asset.value("symbol", std::string{});
            const auto quote = asset.value("quote_symbol", std::string{});
            if (canonical_id.rfind("cfss:asset:", 0U) != 0U ||
                !canonical_ids.insert(canonical_id).second ||
                !verified_crypto_symbols.contains(base) ||
                !canonical_bases.insert(base).second ||
                symbol != base + "USDT" || quote != "USDT" ||
                asset.value("canonical_name", std::string{}).empty())
                throw std::invalid_argument("owner_manifest_canonical_asset_mapping_invalid");
        }
        if (canonical_bases.size() != verified_crypto_symbols.size() ||
            !std::all_of(verified_crypto_symbols.begin(), verified_crypto_symbols.end(),
                         [&canonical_bases](const auto& base) { return canonical_bases.contains(base); }))
            throw std::invalid_argument("owner_manifest_canonical_assets_do_not_match_symbol_set");
    }
    if (!contract.contains("market_reference") || !contract.at("market_reference").is_object())
        throw std::invalid_argument("market_reference_contract_missing");
    const auto& market_reference = contract.at("market_reference");
    if (market_reference.value("artifact_type", std::string{}) != "cfss_market_reference_v1" ||
        market_reference.value("provider_federation_status", std::string{}) != "INCOMPLETE" ||
        market_reference.value("eligibility_status", std::string{}) != "NOT_VERIFIED" ||
        !market_reference.contains("providers") || !market_reference.at("providers").is_array() ||
        market_reference.at("providers").size() != 2U ||
        !market_reference.contains("coinpaprika") || !market_reference.at("coinpaprika").is_object() ||
        !market_reference.contains("okx_index") || !market_reference.at("okx_index").is_object() ||
        !market_reference.contains("cross_source_comparisons") ||
        !market_reference.at("cross_source_comparisons").is_array() ||
        market_reference.at("cross_source_comparisons").size() != 9U)
        throw std::invalid_argument("market_reference_contract_invalid");

    std::set<std::string> canonical_asset_ids;
    std::map<std::string, std::string> canonical_symbols_by_id;
    for (const auto& asset : contract.at("crypto_universe").at("assets")) {
        const auto id = asset.value("canonical_id", std::string{});
        const auto symbol = asset.value("base_symbol", std::string{});
        canonical_asset_ids.insert(id);
        canonical_symbols_by_id.emplace(id, symbol);
    }
    std::set<std::string> reference_provider_ids;
    for (const auto& provider : market_reference.at("providers")) {
        require_string(provider, "provider_id");
        require_string(provider, "source_class");
        require_string(provider, "endpoint");
        require_string(provider, "transport_status");
        require_string(provider, "status");
        require_string(provider, "terms_eligibility");
        require_string(provider, "iran_eligibility");
        require_string(provider, "eligibility_reason");
        if (!provider.contains("production_eligible") ||
            !provider.at("production_eligible").is_boolean())
            throw std::invalid_argument("market_reference_provider_eligibility_invalid");
        if (!provider.contains("authentication_required") ||
            !provider.at("authentication_required").is_boolean() ||
            !provider.contains("retrieved_at_ms") ||
            !provider.at("retrieved_at_ms").is_number_integer())
            throw std::invalid_argument("market_reference_provider_metadata_invalid");
        reference_provider_ids.insert(provider.at("provider_id").get<std::string>());
    }
    if (reference_provider_ids != std::set<std::string>{"coinpaprika", "okx_index"})
        throw std::invalid_argument("market_reference_provider_set_invalid");

    if (!market_reference.contains("futures_venue_eligibility") ||
        !market_reference.at("futures_venue_eligibility").is_array() ||
        market_reference.at("futures_venue_eligibility").empty())
        throw std::invalid_argument("futures_venue_eligibility_policy_missing");
    std::set<std::string> futures_policy_provider_ids;
    bool okx_policy_seen = false;
    for (const auto& policy : market_reference.at("futures_venue_eligibility")) {
        require_string(policy, "provider_id");
        require_string(policy, "terms_eligibility");
        require_string(policy, "iran_eligibility");
        require_string(policy, "operational_mode");
        require_string(policy, "network_status");
        require_string(policy, "reason");
        require_string(policy, "official_source");
        if (!policy.contains("production_eligible") ||
            !policy.at("production_eligible").is_boolean() ||
            !futures_policy_provider_ids.insert(policy.at("provider_id").get<std::string>()).second)
            throw std::invalid_argument("futures_venue_eligibility_policy_invalid");
        if (policy.at("provider_id") == "okx") {
            okx_policy_seen = true;
            const auto okx_index = std::find_if(market_reference.at("providers").begin(),
                market_reference.at("providers").end(), [](const auto& provider) {
                    return provider.value("provider_id", std::string{}) == "okx_index";
                });
            if (okx_index == market_reference.at("providers").end() ||
                okx_index->value("production_eligible", true) !=
                    policy.at("production_eligible").get<bool>())
                throw std::invalid_argument("okx_index_and_futures_eligibility_policy_mismatch");
        }
    }
    if (!okx_policy_seen)
        throw std::invalid_argument("active_futures_provider_policy_missing_okx");

    const auto validate_reference_rows = [&canonical_asset_ids](const nlohmann::json& rows,
                                                                  const std::string& provider_id,
                                                                  bool include_volume) {
        if (!rows.is_array() || rows.size() != 9U)
            throw std::invalid_argument("market_reference_rows_not_exact_nine:" + provider_id);
        std::set<std::string> seen;
        for (const auto& row : rows) {
            require_string(row, "canonical_id");
            require_string(row, "symbol");
            require_string(row, "provider_id");
            require_string(row, "freshness_status");
            require_string(row, "data_quality");
            if (row.at("provider_id") != provider_id ||
                !canonical_asset_ids.contains(row.at("canonical_id").get<std::string>()) ||
                !seen.insert(row.at("canonical_id").get<std::string>()).second)
                throw std::invalid_argument("market_reference_asset_mapping_invalid:" + provider_id);
            if (!row.contains("retrieved_at_ms") || !row.at("retrieved_at_ms").is_number_integer())
                throw std::invalid_argument("market_reference_retrieval_timestamp_missing:" + provider_id);
            if (row.at("data_quality") == "REAL") {
                (void)require_finite_number(row.at("price_usd"), "market_reference_price", true);
                if (!row.contains("source_timestamp_ms") || !row.at("source_timestamp_ms").is_number_integer() ||
                    !row.contains("source_age_ms") || !row.at("source_age_ms").is_number_integer())
                    throw std::invalid_argument("market_reference_source_timestamp_missing:" + provider_id);
                if (include_volume) {
                    (void)require_finite_number(row.at("spot_volume_24h_usd"), "market_reference_spot_volume", false, true);
                    (void)require_finite_number(row.at("market_cap_usd"), "market_reference_market_cap", false, true);
                }
            } else if (row.at("data_quality") != "UNAVAILABLE") {
                throw std::invalid_argument("market_reference_data_quality_invalid:" + provider_id);
            }
        }
    };
    validate_reference_rows(market_reference.at("coinpaprika").value("assets", nlohmann::json::array()),
                            "coinpaprika", true);
    validate_reference_rows(market_reference.at("okx_index").value("assets", nlohmann::json::array()),
                            "okx_index", false);
    for (const auto& comparison : market_reference.at("cross_source_comparisons")) {
        require_string(comparison, "canonical_id");
        require_string(comparison, "symbol");
        if (!canonical_asset_ids.contains(comparison.at("canonical_id").get<std::string>()) ||
            comparison.value("deviation_status", std::string{}) != "NOT_CALIBRATED")
            throw std::invalid_argument("market_reference_comparison_invalid");
        validate_nullable_number(comparison.value("price_deviation_pct", nlohmann::json{}),
                                 "market_reference_price_deviation");
    }

    if (!market_reference.contains("provider_federation") ||
        !market_reference.at("provider_federation").is_object())
        throw std::invalid_argument("market_wide_provider_federation_missing");
    const auto& federation = market_reference.at("provider_federation");
    const std::string federation_status = federation.value("status", std::string{});
    const std::string production_universe_status =
        federation.value("production_universe_status", std::string{});
    if (federation.value("schema_version", std::string{}) != "1.0.0" ||
        (federation_status != "PROVIDER_DISCOVERY_PARTIAL" &&
         federation_status != "TWO_FRESH_LICENSE_ELIGIBLE_PROVIDERS_FULL_NINE_ASSET_MATCH") ||
        (production_universe_status != "DISCOVERY_ONLY_NOT_FROZEN" &&
         production_universe_status != "PRODUCTION_UNIVERSE_FROZEN") ||
        federation.value("required_asset_count", std::size_t{0}) != 9U ||
        !federation.contains("providers") || !federation.at("providers").is_array() ||
        federation.at("providers").size() != 4U ||
        !federation.contains("candidate_seed") || !federation.at("candidate_seed").is_array() ||
        federation.at("candidate_seed").size() != 9U ||
        !federation.contains("capability_registry") || !federation.at("capability_registry").is_array() ||
        !federation.contains("field_routes") || !federation.at("field_routes").is_array() ||
        federation.at("field_routes").size() != 9U)
        throw std::invalid_argument("market_wide_provider_federation_contract_invalid");

    const std::set<std::string> allowed_aggregators{
        "coinmarketcap", "coingecko", "coinranking", "coinpaprika"
    };
    std::set<std::string> observed_aggregators;
    for (const auto& provider : federation.at("providers")) {
        require_string(provider, "provider_id");
        require_string(provider, "status");
        require_string(provider, "license_status");
        require_string(provider, "freshness_status");
        if (!allowed_aggregators.contains(provider.at("provider_id").get<std::string>()) ||
            !observed_aggregators.insert(provider.at("provider_id").get<std::string>()).second)
            throw std::invalid_argument("market_wide_provider_identity_invalid");
    }
    if (observed_aggregators != allowed_aggregators)
        throw std::invalid_argument("market_wide_provider_set_incomplete");

    std::set<std::string> candidate_asset_ids;
    std::size_t two_source_candidate_count = 0U;
    for (const auto& candidate : federation.at("candidate_seed")) {
        require_string(candidate, "canonical_asset_id");
        require_string(candidate, "canonical_symbol");
        require_string(candidate, "classification");
        require_string(candidate, "matched_provider_pair");
        require_string(candidate, "price_deviation_status");
        const auto id = candidate.at("canonical_asset_id").get<std::string>();
        if (!canonical_asset_ids.contains(id) || !candidate_asset_ids.insert(id).second ||
            candidate.at("canonical_symbol") != canonical_symbols_by_id.at(id))
            throw std::invalid_argument("market_wide_candidate_asset_identity_invalid");
        if (candidate.at("classification") == "TWO_SOURCE_IDENTITY_MATCHED") {
            ++two_source_candidate_count;
            if (!candidate.contains("price_difference_bps") ||
                !candidate.at("price_difference_bps").is_number() ||
                candidate.at("price_deviation_status") != "OBSERVED_NOT_CALIBRATED")
                throw std::invalid_argument("market_wide_candidate_deviation_invalid");
        } else if (candidate.at("classification") == "ONE_SOURCE_IDENTITY_MATCHED" ||
                   candidate.at("classification") == "UNAVAILABLE") {
            if (!candidate.contains("price_difference_bps") ||
                !candidate.at("price_difference_bps").is_null() ||
                candidate.at("price_deviation_status") != "UNAVAILABLE")
                throw std::invalid_argument("market_wide_candidate_unavailable_deviation_invalid");
        } else {
            throw std::invalid_argument("market_wide_candidate_classification_invalid");
        }
    }
    if (candidate_asset_ids != canonical_asset_ids ||
        federation.value("matched_asset_count", std::size_t{0}) != two_source_candidate_count)
        throw std::invalid_argument("market_wide_candidate_coverage_invalid");

    std::set<std::string> route_asset_ids;
    std::size_t multi_source_route_count = 0U;
    for (const auto& route : federation.at("field_routes")) {
        require_string(route, "canonical_asset_id");
        require_string(route, "canonical_symbol");
        require_string(route, "field");
        require_string(route, "market_scope");
        require_string(route, "unit");
        require_string(route, "quote_currency");
        require_string(route, "route_status");
        require_string(route, "independence_basis");
        const auto id = route.at("canonical_asset_id").get<std::string>();
        if (!canonical_asset_ids.contains(id) || !route_asset_ids.insert(id).second ||
            route.at("canonical_symbol") != canonical_symbols_by_id.at(id) ||
            route.at("field") != "price_usd" ||
            route.at("market_scope") != "SPOT_REFERENCE" ||
            route.at("unit") != "USD_PER_ASSET" ||
            route.at("quote_currency") != "USD" ||
            !route.contains("eligible_provider_ids") ||
            !route.at("eligible_provider_ids").is_array())
            throw std::invalid_argument("market_wide_field_route_identity_invalid");
        const auto& provider_ids = route.at("eligible_provider_ids");
        const auto provider_count = route.value("eligible_provider_count", std::size_t{0});
        std::set<std::string> unique_provider_ids;
        for (const auto& provider_id : provider_ids) {
            if (!provider_id.is_string() ||
                !allowed_aggregators.contains(provider_id.get<std::string>()) ||
                !unique_provider_ids.insert(provider_id.get<std::string>()).second)
                throw std::invalid_argument("market_wide_field_route_provider_invalid");
        }
        if (provider_count != provider_ids.size())
            throw std::invalid_argument("market_wide_field_route_provider_count_invalid");
        const auto route_status = route.at("route_status").get<std::string>();
        if ((route_status == "REAL_MULTI_SOURCE" && provider_count >= 2U) ||
            (route_status == "REAL_SINGLE_SOURCE" && provider_count == 1U) ||
            (route_status == "UNAVAILABLE" && provider_count == 0U)) {
            if (route_status == "REAL_MULTI_SOURCE") ++multi_source_route_count;
        } else {
            throw std::invalid_argument("market_wide_field_route_status_invalid");
        }
    }
    if (route_asset_ids != canonical_asset_ids ||
        federation.value("matched_price_route_count", std::size_t{0}) != multi_source_route_count)
        throw std::invalid_argument("market_wide_field_route_coverage_invalid");

    for (const auto& capability : federation.at("capability_registry")) {
        require_string(capability, "provider_id");
        require_string(capability, "field");
        require_string(capability, "market_scope");
        require_string(capability, "unit");
        require_string(capability, "quote_currency");
        require_string(capability, "license_status");
        require_string(capability, "runtime_status");
        if (!allowed_aggregators.contains(capability.at("provider_id").get<std::string>()) ||
            capability.at("field") != "price_usd" ||
            capability.at("market_scope") != "SPOT_REFERENCE" ||
            capability.at("unit") != "USD_PER_ASSET" ||
            capability.at("quote_currency") != "USD" ||
            !capability.contains("canonical_assets") ||
            !capability.at("canonical_assets").is_array() ||
            !capability.contains("max_age_ms") || !capability.at("max_age_ms").is_number_integer() ||
            capability.at("max_age_ms").get<std::int64_t>() <= 0)
            throw std::invalid_argument("market_wide_capability_registry_invalid");
        for (const auto& symbol : capability.at("canonical_assets")) {
            if (!symbol.is_string() || symbol.get<std::string>().empty() ||
                std::none_of(canonical_symbols_by_id.begin(), canonical_symbols_by_id.end(),
                    [&symbol](const auto& entry) { return entry.second == symbol.get<std::string>(); }))
                throw std::invalid_argument("market_wide_capability_asset_invalid");
        }
    }

    if (federation_status == "TWO_FRESH_LICENSE_ELIGIBLE_PROVIDERS_FULL_NINE_ASSET_MATCH" &&
        (production_universe_status != "PRODUCTION_UNIVERSE_FROZEN" ||
         federation.value("production_eligible_fresh_provider_count", 0) < 2 ||
         federation.value("matched_asset_count", std::size_t{0}) != 9U ||
         federation.value("matched_price_route_count", std::size_t{0}) != 9U ||
         two_source_candidate_count != 9U || multi_source_route_count != 9U))
        throw std::invalid_argument("market_wide_provider_federation_false_pass");

    require_string(contract.at("provider"), "primary_provider_id");
    if (!contract.contains("instruments") || !contract.at("instruments").is_array() || contract.at("instruments").empty())
        throw std::invalid_argument("contract_instruments_missing");
    nlohmann::json artifact = {
        {"artifact_type", "cfss_l2_status_v1"}, {"source_schema_version", "1.0.0"},
        {"source_run_id", contract.at("run_id")}, {"source_scan_id", contract.at("scan_id")},
        {"created_at_epoch_ms", now_ms},
        {"instruments", nlohmann::json::array()}
    };
    std::unordered_set<std::string> seen_instrument_ids;
    std::unordered_set<std::string> seen_symbols;
    for (const auto& instrument : contract.at("instruments")) {
        for (const char* key : {"instrument_id", "unified_symbol", "base", "quote", "settle",
                                "contract_type", "provider_id", "timeframe"}) require_string(instrument, key);
        if (instrument.at("contract_type") != "linear_perpetual" ||
            instrument.at("quote") != "USDT" || instrument.at("settle") != "USDT")
            throw std::invalid_argument("instrument_contract_identity_not_supported");
        if (!verified_crypto_symbols.empty() &&
            !verified_crypto_symbols.contains(instrument.at("base").get<std::string>()))
            throw std::invalid_argument("instrument_base_not_in_verified_crypto_universe");
        if (!seen_instrument_ids.insert(instrument.at("instrument_id").get<std::string>()).second ||
            !seen_symbols.insert(instrument.at("unified_symbol").get<std::string>()).second)
            throw std::invalid_argument("duplicate_instrument_identity");
        if (instrument.contains("contract_size") && !instrument.at("contract_size").is_null())
            (void)require_finite_number(instrument.at("contract_size"), "contract_size", true);
        if (instrument.at("timeframe") != "1h") throw std::invalid_argument("instrument_timeframe_mismatch");
        for (const char* key : {"candles", "funding", "open_interest"}) {
            if (!instrument.contains(key)) throw std::invalid_argument(std::string("instrument_series_missing:") + key);
            validate_time_series(instrument.at(key), key, now_ms);
        }
        bool candles_valid = !instrument.at("candles").empty();
        std::int64_t latest_candle_ms = 0;
        for (const auto& candle : instrument.at("candles")) {
            for (const char* key : {"open", "high", "low", "close"}) (void)require_finite_number(candle.at(key), key, true);
            (void)require_finite_number(candle.at("volume"), "volume", false, true);
            (void)require_finite_number(candle.at("volume_base"), "volume_base", false, true);
            (void)require_finite_number(candle.at("volume_quote"), "volume_quote", false, true);
            require_string(candle, "price_currency");
            require_string(candle, "volume_unit");
            require_string(candle, "volume_base_currency");
            require_string(candle, "volume_quote_currency");
            require_string(candle, "retrieved_at_utc");
            if (candle.at("price_currency") != instrument.at("quote") ||
                candle.at("volume_unit") != "contracts" ||
                candle.at("volume_base_currency") != instrument.at("base") ||
                candle.at("volume_quote_currency") != instrument.at("quote"))
                throw std::invalid_argument("ohlcv_volume_unit_or_currency_mismatch");
            if (!candle.contains("closed") || candle.at("closed") != true)
                throw std::invalid_argument("incomplete_candle_in_l1_contract");
            const auto candle_ts = candle.at("timestamp_ms").get<std::int64_t>();
            if (candle_ts + 3'600'000LL > now_ms)
                throw std::invalid_argument("candle_not_completed_at_acquisition");
            const double open = candle.at("open").get<double>();
            const double high = candle.at("high").get<double>();
            const double low = candle.at("low").get<double>();
            const double close = candle.at("close").get<double>();
            if (high < std::max({open, low, close}) || low > std::min({open, high, close}))
                throw std::invalid_argument("ohlcv_relationship_invalid");
            latest_candle_ms = candle.at("timestamp_ms").get<std::int64_t>();
        }
        for (const auto& row : instrument.at("funding")) {
            require_string(row, "retrieved_at_utc");
            require_string(row, "funding_rate_unit");
            require_string(row, "mark_price_currency");
            if (row.at("funding_rate_unit") != "fraction" || row.at("mark_price_currency") != instrument.at("quote"))
                throw std::invalid_argument("funding_unit_or_currency_mismatch");
            if (!row.contains("funding_rate") || !row.contains("mark_price"))
                throw std::invalid_argument("funding_nullable_fields_missing");
            validate_nullable_number(row.at("funding_rate"), "funding_rate");
            validate_nullable_number(row.at("mark_price"), "mark_price", true);
        }
        for (const auto& row : instrument.at("open_interest")) {
            require_string(row, "retrieved_at_utc");
            if (!row.contains("open_interest") || !row.contains("open_interest_base") ||
                !row.contains("open_interest_value_usd"))
                throw std::invalid_argument("open_interest_nullable_fields_missing");
            require_string(row, "open_interest_unit");
            require_string(row, "open_interest_base_currency");
            require_string(row, "open_interest_value_currency");
            if (row.at("open_interest_unit") != "contracts" ||
                row.at("open_interest_base_currency") != instrument.at("base") ||
                row.at("open_interest_value_currency") != "USD")
                throw std::invalid_argument("open_interest_unit_or_currency_mismatch");
            validate_nullable_number(row.at("open_interest"), "open_interest", true);
            // مقدار پایهٔ OI می‌تواند صفر باشد؛ قرارداد JSON نیز minimum=0 تعریف کرده است.
            if (!row.at("open_interest_base").is_null())
                (void)require_finite_number(row.at("open_interest_base"), "open_interest_base", false, true);
            validate_nullable_number(row.at("open_interest_value_usd"), "open_interest_value_usd", true);
        }
        const bool latest_fresh = latest_candle_ms > 0 && now_ms >= latest_candle_ms &&
                                  (now_ms - latest_candle_ms) <= 3LL * 3'600'000LL;
        const bool availability_ok = instrument.contains("availability") && instrument.at("availability").is_object();
        if (!availability_ok) throw std::invalid_argument("instrument_availability_missing");
        const auto ohlcv_status = instrument.at("availability").value("ohlcv", std::string{"UNAVAILABLE"});
        const auto funding_status = instrument.at("availability").value("funding", std::string{"UNAVAILABLE"});
        const auto oi_status = instrument.at("availability").value("open_interest", std::string{"UNAVAILABLE"});
        const auto valid_status = [](const std::string& status) {
            return status == "AVAILABLE" || status == "PARTIAL" || status == "UNAVAILABLE";
        };
        if (!valid_status(ohlcv_status) || !valid_status(funding_status) || !valid_status(oi_status))
            throw std::invalid_argument("instrument_availability_status_invalid");
        const bool ohlcv_available = ohlcv_status == "AVAILABLE";
        if (!instrument.contains("coverage") || !instrument.at("coverage").is_object())
            throw std::invalid_argument("instrument_coverage_missing");
        const auto& coverage = instrument.at("coverage");
        const auto funding_freshness = coverage.value("funding_freshness_status", std::string{"UNAVAILABLE"});
        const auto oi_freshness = coverage.value("open_interest_freshness_status", std::string{"UNAVAILABLE"});
        const auto valid_freshness = [](const std::string& status) {
            return status == "FRESH" || status == "STALE" || status == "UNAVAILABLE";
        };
        if (!valid_freshness(funding_freshness) || !valid_freshness(oi_freshness))
            throw std::invalid_argument("instrument_freshness_status_invalid");
        const auto age_is_within_limit = [&](const char* age_key, const char* max_key,
                                             const std::string& status, std::int64_t hard_cap_ms) {
            const auto age = coverage.value(age_key, nlohmann::json(nullptr));
            const auto maximum = coverage.value(max_key, nlohmann::json(0));
            if (!maximum.is_number_integer() || maximum.get<std::int64_t>() < 0 ||
                maximum.get<std::int64_t>() > hard_cap_ms) return false;
            if (status == "UNAVAILABLE")
                return maximum.get<std::int64_t>() == 0 &&
                       (age.is_null() || (age.is_number_integer() && age.get<std::int64_t>() >= 0));
            if (!age.is_number_integer() || maximum.get<std::int64_t>() <= 0 ||
                age.get<std::int64_t>() < 0) return false;
            const auto age_ms = age.get<std::int64_t>();
            const auto max_ms = maximum.get<std::int64_t>();
            return status == "FRESH" ? age_ms <= max_ms : age_ms > max_ms;
        };
        const bool funding_fresh = funding_freshness == "FRESH" && age_is_within_limit(
            "funding_latest_age_ms", "funding_max_age_ms", funding_freshness,
            24LL * 60LL * 60LL * 1000LL);
        const bool oi_fresh = oi_freshness == "FRESH" && age_is_within_limit(
            "open_interest_latest_age_ms", "open_interest_max_age_ms", oi_freshness,
            3LL * 60LL * 60LL * 1000LL);
        const bool full_data = funding_status == "AVAILABLE" && oi_status == "AVAILABLE" &&
                               funding_fresh && oi_fresh;
        const auto& market_reference = contract.at("market_reference");
        const auto& provider_federation = market_reference.at("provider_federation");
        const bool market_reference_federation_pass =
            provider_federation.value("status", std::string{}) ==
                "TWO_FRESH_LICENSE_ELIGIBLE_PROVIDERS_FULL_NINE_ASSET_MATCH" &&
            provider_federation.value("production_universe_status", std::string{}) ==
                "PRODUCTION_UNIVERSE_FROZEN" &&
            provider_federation.value("matched_asset_count", std::size_t{0}) == 9U &&
            provider_federation.value("matched_price_route_count", std::size_t{0}) == 9U;
        const auto provider_policy = futures_provider_policy_status(
            market_reference, instrument.value("provider_id", std::string{}));
        const bool futures_provider_eligible = provider_policy.first;
        const bool admitted = candles_valid && latest_fresh && ohlcv_available && full_data &&
                              market_reference_federation_pass && futures_provider_eligible;
        const std::string reason_code = !futures_provider_eligible ? "FUTURES_PROVIDER_POLICY_BLOCKED" :
            (!candles_valid ? "OHLCV_EMPTY" :
            (!latest_fresh || !ohlcv_available ? "OHLCV_STALE_OR_UNAVAILABLE" :
             (funding_status != "AVAILABLE" ? "FUNDING_DATA_DEGRADED" :
              (!funding_fresh ? "FUNDING_STALE" :
               (oi_status != "AVAILABLE" ? "OPEN_INTEREST_DATA_DEGRADED" :
                (!oi_fresh ? "OPEN_INTEREST_STALE" :
                 (!market_reference_federation_pass ? "MARKET_REFERENCE_FEDERATION_INCOMPLETE" :
                  "NO_STRATEGY_ADMITTED")))))));
        artifact["instruments"].push_back({
            {"instrument_id", instrument.at("instrument_id")}, {"symbol", instrument.at("unified_symbol")},
            {"provider_id", instrument.at("provider_id")},
            {"provider_eligibility_status", futures_provider_eligible ? "ELIGIBLE" : "BLOCKED"},
            {"provider_eligibility_reason", provider_policy.second},
            {"state", admitted ? "NO_QUALIFIED_SETUP" : "MARKET_DATA_DEGRADED"},
            {"reason_code", reason_code},
            {"data_quality", admitted ? "REAL" : "PARTIAL"},
            {"confidence_status", "NOT_CALIBRATED"}, {"actionable", false},
            {"latest_candle_timestamp_ms", latest_candle_ms}
        });
    }
    return artifact;
}
} // namespace cfss
