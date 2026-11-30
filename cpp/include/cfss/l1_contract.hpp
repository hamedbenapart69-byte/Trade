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
inline void validate_time_series(const nlohmann::json& rows, const char* field, std::int64_t now_ms) {
    if (!rows.is_array()) throw std::invalid_argument(std::string("contract_series_not_array:") + field);
    std::int64_t previous = 0;
    for (const auto& row : rows) {
        if (!row.is_object() || !row.contains("timestamp_ms") || !row.at("timestamp_ms").is_number_integer())
            throw std::invalid_argument(std::string("contract_timestamp_invalid:") + field);
        const auto timestamp = row.at("timestamp_ms").get<std::int64_t>();
        if (timestamp <= previous || timestamp <= 0)
            throw std::invalid_argument(std::string("contract_timestamp_not_strictly_increasing:") + field);
        if (timestamp > now_ms)
            throw std::invalid_argument(std::string("contract_future_timestamp:") + field);
        previous = timestamp;
    }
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
        if (!crypto_universe.is_object() ||
            crypto_universe.value("artifact_type", std::string{}) != "cfss_crypto_universe_v1" ||
            crypto_universe.value("status", std::string{}) != "OWNER_MANIFEST_VERIFIED" ||
            crypto_universe.value("provider_id", std::string{}) != "owner_manifest" ||
            crypto_universe.value("source_endpoint", std::string{}) != "config/universe.json" ||
            crypto_universe.value("freshness_status", std::string{}) != "OWNER_CONFIG" ||
            crypto_universe.value("manifest_path", std::string{}) != "config/universe.json" ||
            crypto_universe.value("manifest_sha256", std::string{}).size() != 64U ||
            crypto_universe.value("selection_freeze_status", std::string{}) != "NOT_VERIFIED" ||
            !crypto_universe.contains("manifest_loaded_at_ms") ||
            !crypto_universe.at("manifest_loaded_at_ms").is_number_integer() ||
            !crypto_universe.contains("symbols") || !crypto_universe.at("symbols").is_array() ||
            crypto_universe.at("symbols").size() != 9U ||
            crypto_universe.value("canonical_id_namespace", std::string{}) != "cfss:asset" ||
            !crypto_universe.contains("assets") || !crypto_universe.at("assets").is_array() ||
            crypto_universe.at("assets").size() != 9U ||
            !crypto_universe.contains("selection_freeze") || !crypto_universe.at("selection_freeze").is_object() ||
            crypto_universe.at("selection_freeze").value("status", std::string{}) != "NOT_VERIFIED")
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
        market_reference.at("providers").size() != 4U ||
        !market_reference.contains("coinpaprika") || !market_reference.at("coinpaprika").is_object() ||
        !market_reference.contains("okx_index") || !market_reference.at("okx_index").is_object() ||
        !market_reference.contains("defillama") || !market_reference.at("defillama").is_object() ||
        !market_reference.contains("coinranking") || !market_reference.at("coinranking").is_object() ||
        !market_reference.contains("market_wide_cross_source_comparisons") ||
        !market_reference.at("market_wide_cross_source_comparisons").is_array() ||
        market_reference.at("market_wide_cross_source_comparisons").size() != 9U ||
        !market_reference.contains("cross_source_comparisons") ||
        !market_reference.at("cross_source_comparisons").is_array() ||
        market_reference.at("cross_source_comparisons").size() != 9U)
        throw std::invalid_argument("market_reference_contract_invalid");

    std::set<std::string> canonical_asset_ids;
    for (const auto& asset : contract.at("crypto_universe").at("assets"))
        canonical_asset_ids.insert(asset.value("canonical_id", std::string{}));
    std::set<std::string> reference_provider_ids;
    for (const auto& provider : market_reference.at("providers")) {
        require_string(provider, "provider_id");
        require_string(provider, "source_class");
        require_string(provider, "endpoint");
        require_string(provider, "transport_status");
        require_string(provider, "status");
        if (!provider.contains("authentication_required") ||
            !provider.at("authentication_required").is_boolean() ||
            !provider.contains("retrieved_at_ms") ||
            !provider.at("retrieved_at_ms").is_number_integer())
            throw std::invalid_argument("market_reference_provider_metadata_invalid");
        reference_provider_ids.insert(provider.at("provider_id").get<std::string>());
    }
    if (reference_provider_ids != std::set<std::string>{"coinpaprika", "okx_index", "defillama_price_oracle", "coinranking_market_aggregator"})
        throw std::invalid_argument("market_reference_provider_set_invalid");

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

    const auto& defillama_rows = market_reference.at("defillama").value("assets", nlohmann::json::array());
    if (!defillama_rows.is_array() || defillama_rows.size() != 9U)
        throw std::invalid_argument("market_reference_rows_not_exact_nine:defillama_price_oracle");
    std::set<std::string> defillama_seen;
    for (const auto& row : defillama_rows) {
        require_string(row, "canonical_id");
        require_string(row, "symbol");
        require_string(row, "provider_id");
        require_string(row, "freshness_status");
        require_string(row, "data_quality");
        require_string(row, "mapping_status");
        if (row.at("provider_id") != "defillama_price_oracle" ||
            !canonical_asset_ids.contains(row.at("canonical_id").get<std::string>()) ||
            !defillama_seen.insert(row.at("canonical_id").get<std::string>()).second)
            throw std::invalid_argument("market_reference_asset_mapping_invalid:defillama_price_oracle");
        if (!row.contains("retrieved_at_ms") || !row.at("retrieved_at_ms").is_number_integer())
            throw std::invalid_argument("market_reference_retrieval_timestamp_missing:defillama_price_oracle");
        if (!row.contains("price_usd") || !row.contains("confidence") ||
            !row.contains("source_timestamp_ms") || !row.contains("source_age_ms"))
            throw std::invalid_argument("market_reference_defillama_fields_missing");
        if (!row.at("confidence").is_null()) {
            const auto confidence = require_finite_number(row.at("confidence"), "market_reference_defillama_confidence");
            if (confidence < 0.0 || confidence > 1.0)
                throw std::invalid_argument("market_reference_defillama_confidence_out_of_range");
        }
        if (row.at("data_quality") == "REAL") {
            (void)require_finite_number(row.at("price_usd"), "market_reference_defillama_price", true);
            if (row.at("freshness_status") != "LIVE" || row.at("confidence").is_null() ||
                require_finite_number(row.at("confidence"), "market_reference_defillama_confidence") < 0.90 ||
                !row.at("source_timestamp_ms").is_number_integer() ||
                !row.at("source_age_ms").is_number_integer())
                throw std::invalid_argument("market_reference_defillama_real_data_invalid");
        } else if (row.at("data_quality") == "PROXY") {
            (void)require_finite_number(row.at("price_usd"), "market_reference_defillama_proxy_price", true);
        } else if (row.at("data_quality") == "UNAVAILABLE") {
            if (!row.at("price_usd").is_null())
                throw std::invalid_argument("market_reference_defillama_unavailable_price_present");
        } else {
            throw std::invalid_argument("market_reference_data_quality_invalid:defillama_price_oracle");
        }
    }

    const auto& coinranking_rows = market_reference.at("coinranking").value("assets", nlohmann::json::array());
    if (!coinranking_rows.is_array() || coinranking_rows.size() != 9U)
        throw std::invalid_argument("market_reference_rows_not_exact_nine:coinranking_market_aggregator");
    std::set<std::string> coinranking_seen;
    for (const auto& row : coinranking_rows) {
        require_string(row, "canonical_id");
        require_string(row, "symbol");
        require_string(row, "provider_id");
        require_string(row, "freshness_status");
        require_string(row, "data_quality");
        require_string(row, "mapping_status");
        require_string(row, "confidence_status");
        if (row.at("provider_id") != "coinranking_market_aggregator" ||
            !canonical_asset_ids.contains(row.at("canonical_id").get<std::string>()) ||
            !coinranking_seen.insert(row.at("canonical_id").get<std::string>()).second ||
            row.at("confidence_status") != "NOT_PROVIDED")
            throw std::invalid_argument("market_reference_asset_mapping_invalid:coinranking_market_aggregator");
        if (!row.contains("retrieved_at_ms") || !row.at("retrieved_at_ms").is_number_integer() ||
            !row.contains("coinmarketcap_id") || !row.at("coinmarketcap_id").is_number_integer() ||
            !row.contains("price_usd") || !row.contains("source_timestamp_ms") ||
            !row.contains("source_age_ms") || !row.contains("market_count") ||
            !row.contains("exchange_count") || !row.contains("low_volume"))
            throw std::invalid_argument("market_reference_coinranking_fields_missing");
        const auto quality = row.at("data_quality").get<std::string>();
        if (quality == "REAL") {
            (void)require_finite_number(row.at("price_usd"), "market_reference_coinranking_price", true);
            if (row.at("freshness_status") != "LIVE" ||
                !row.at("source_timestamp_ms").is_number_integer() ||
                !row.at("source_age_ms").is_number_integer() ||
                !row.at("market_count").is_number_integer() || row.at("market_count").get<std::int64_t>() <= 0 ||
                !row.at("exchange_count").is_number_integer() || row.at("exchange_count").get<std::int64_t>() <= 0 ||
                !row.at("low_volume").is_boolean() || row.at("low_volume").get<bool>())
                throw std::invalid_argument("market_reference_coinranking_real_data_invalid");
        } else if (quality == "PROXY") {
            (void)require_finite_number(row.at("price_usd"), "market_reference_coinranking_proxy_price", true);
            if (!row.at("source_timestamp_ms").is_number_integer() ||
                !row.at("source_age_ms").is_number_integer())
                throw std::invalid_argument("market_reference_coinranking_proxy_timestamp_missing");
        } else if (quality == "UNAVAILABLE") {
            if (!row.at("price_usd").is_null())
                throw std::invalid_argument("market_reference_coinranking_unavailable_price_present");
        } else {
            throw std::invalid_argument("market_reference_data_quality_invalid:coinranking_market_aggregator");
        }
    }

    for (const auto& comparison : market_reference.at("market_wide_cross_source_comparisons")) {
        require_string(comparison, "canonical_id");
        require_string(comparison, "symbol");
        require_string(comparison, "comparison_status");
        if (!canonical_asset_ids.contains(comparison.at("canonical_id").get<std::string>()) ||
            comparison.value("deviation_status", std::string{}) != "NOT_CALIBRATED")
            throw std::invalid_argument("market_reference_market_wide_comparison_invalid");
        validate_nullable_number(comparison.value("coinpaprika_price_usd", nlohmann::json{}),
                                 "market_reference_coinpaprika_price");
        validate_nullable_number(comparison.value("defillama_price_usd", nlohmann::json{}),
                                 "market_reference_defillama_price");
        validate_nullable_number(comparison.value("coinranking_price_usd", nlohmann::json{}),
                                 "market_reference_coinranking_price");
        validate_nullable_number(comparison.value("coinranking_age_ms", nlohmann::json{}),
                                 "market_reference_coinranking_age");
        validate_nullable_number(comparison.value("price_deviation_pct", nlohmann::json{}),
                                 "market_reference_market_wide_deviation");
    }

    for (const auto& comparison : market_reference.at("cross_source_comparisons")) {
        require_string(comparison, "canonical_id");
        require_string(comparison, "symbol");
        if (!canonical_asset_ids.contains(comparison.at("canonical_id").get<std::string>()) ||
            comparison.value("deviation_status", std::string{}) != "NOT_CALIBRATED")
            throw std::invalid_argument("market_reference_comparison_invalid");
        validate_nullable_number(comparison.value("price_deviation_pct", nlohmann::json{}),
                                 "market_reference_price_deviation");
    }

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
        const bool market_reference_federation_pass =
            contract.at("market_reference").value("provider_federation_status", std::string{"INCOMPLETE"}) == "PASS";
        const bool admitted = candles_valid && latest_fresh && ohlcv_available && full_data &&
                              market_reference_federation_pass;
        const std::string reason_code = !candles_valid ? "OHLCV_EMPTY" :
            (!latest_fresh || !ohlcv_available ? "OHLCV_STALE_OR_UNAVAILABLE" :
             (funding_status != "AVAILABLE" ? "FUNDING_DATA_DEGRADED" :
              (!funding_fresh ? "FUNDING_STALE" :
               (oi_status != "AVAILABLE" ? "OPEN_INTEREST_DATA_DEGRADED" :
                (!oi_fresh ? "OPEN_INTEREST_STALE" :
                 (!market_reference_federation_pass ? "MARKET_REFERENCE_FEDERATION_INCOMPLETE" :
                  "NO_STRATEGY_ADMITTED"))))));
        artifact["instruments"].push_back({
            {"instrument_id", instrument.at("instrument_id")}, {"symbol", instrument.at("unified_symbol")},
            {"provider_id", instrument.at("provider_id")},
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
