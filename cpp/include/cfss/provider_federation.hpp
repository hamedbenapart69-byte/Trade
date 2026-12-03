#pragma once

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace cfss::federation {

using json = nlohmann::json;

inline bool has_text(const json& value, const char* key) {
    return value.is_object() && value.contains(key) && value.at(key).is_string() &&
           !value.at(key).get<std::string>().empty();
}

// A license/geography status is acceptable when provider-confirmed (VERIFIED) or when the
// account owner has recorded an explicit decision (OWNER_ACCEPTED). OWNER_ACCEPTED is never
// a provider confirmation; it is honoured only if a matching owner_decisions entry covers
// the provider, so a registry row cannot self-assign it.
inline bool owner_decision_covers(const json& registry, const std::string& provider_id) {
    if (!registry.is_object() || !registry.contains("owner_decisions") ||
        !registry.at("owner_decisions").is_array()) return false;
    for (const auto& decision : registry.at("owner_decisions")) {
        if (!decision.is_object() ||
            decision.value("status", std::string{}) != "OWNER_ACCEPTED" ||
            !has_text(decision, "decision_id") || !has_text(decision, "accepted_on") ||
            !decision.contains("provider_ids") || !decision.at("provider_ids").is_array()) continue;
        for (const auto& id : decision.at("provider_ids"))
            if (id.is_string() && id.get<std::string>() == provider_id) return true;
    }
    return false;
}

inline bool status_acceptable(const json& registry, const std::string& provider_id,
                              const std::string& status) {
    if (status == "VERIFIED") return true;
    return status == "OWNER_ACCEPTED" && owner_decision_covers(registry, provider_id);
}

inline bool provider_is_qualified(const json& registry, const std::string& provider_id) {
    if (!registry.is_object() || !registry.contains("providers") ||
        !registry.at("providers").is_array()) return false;

    for (const auto& provider : registry.at("providers")) {
        if (!provider.is_object() ||
            provider.value("provider_id", std::string{}) != provider_id) continue;
        return provider.value("runtime_status", std::string{}) == "LIVE" &&
               provider.value("free_tier_status", std::string{}) == "VERIFIED" &&
               status_acceptable(registry, provider_id, provider.value("license_status", std::string{})) &&
               status_acceptable(registry, provider_id, provider.value("geography_status", std::string{})) &&
               provider.value("production_eligible", false);
    }
    return false;
}

inline bool independence_pair_verified(const json& registry,
                                       const std::string& left_provider_id,
                                       const std::string& right_provider_id) {
    if (left_provider_id.empty() || right_provider_id.empty() ||
        left_provider_id == right_provider_id ||
        !registry.is_object() || !registry.contains("independence_assessments") ||
        !registry.at("independence_assessments").is_array()) return false;

    for (const auto& assessment : registry.at("independence_assessments")) {
        if (!assessment.is_object()) continue;
        const auto a=assessment.value("provider_a",std::string{});
        const auto b=assessment.value("provider_b",std::string{});
        const bool pair_matches=(a==left_provider_id && b==right_provider_id) ||
                                (a==right_provider_id && b==left_provider_id);
        if (!pair_matches) continue;
        return assessment.value("status",std::string{})=="VERIFIED_ACCEPTABLE" &&
               has_text(assessment,"methodology_id") &&
               has_text(assessment,"verification_evidence_id");
    }
    return false;
}

inline bool independent_reference_pair_qualified(const json& registry,
                                                  const std::string& left_provider_id,
                                                  const std::string& right_provider_id) {
    return left_provider_id != right_provider_id &&
           provider_is_qualified(registry,left_provider_id) &&
           provider_is_qualified(registry,right_provider_id) &&
           independence_pair_verified(registry,left_provider_id,right_provider_id);
}

inline bool record_is_usable(const json& record, std::int64_t now_ms,
                             std::int64_t max_age_ms) {
    if (max_age_ms < 0 || !record.is_object() || !has_text(record, "provider_id") ||
        !has_text(record, "canonical_asset_id") ||
        !has_text(record, "market_scope") || !has_text(record, "field") ||
        !has_text(record, "unit") || !has_text(record, "interval") ||
        !has_text(record, "methodology_id")) return false;

    if (record.value("data_class", std::string{}) != "REAL" ||
        record.value("quality_status", std::string{}) != "VERIFIED_REAL") return false;

    if (!record.contains("value") || !record.at("value").is_number()) return false;
    const double value = record.at("value").get<double>();
    if (!std::isfinite(value)) return false;

    if (!record.contains("event_timestamp_ms") ||
        !record.at("event_timestamp_ms").is_number_integer()) return false;
    const auto event_ms = record.at("event_timestamp_ms").get<std::int64_t>();
    if (event_ms <= 0 || event_ms > now_ms || now_ms - event_ms > max_age_ms) return false;

    if (!record.contains("retrieved_at_ms") ||
        !record.at("retrieved_at_ms").is_number_integer()) return false;
    const auto retrieved_ms = record.at("retrieved_at_ms").get<std::int64_t>();
    constexpr std::int64_t kMaxEventAheadOfReceiveMs = 10000LL;
    if (retrieved_ms <= 0 || retrieved_ms > now_ms ||
        retrieved_ms + kMaxEventAheadOfReceiveMs < event_ms) return false;

    // Record-level statuses: VERIFIED, or OWNER_ACCEPTED (registry-checked in route_field and
    // provider_is_qualified; a record alone cannot establish an owner decision).
    for (const char* key : {"license_status", "geography_status"}) {
        const auto status = record.value(key, std::string{});
        if (status != "VERIFIED" && status != "OWNER_ACCEPTED") return false;
    }

    return true;
}

inline json apply_registry_qualification(json record, const json& registry) {
    if (!record.is_object()) return record;
    const auto provider_id = record.value("provider_id", std::string{});
    const json* provider = nullptr;
    if (registry.is_object() && registry.contains("providers") &&
        registry.at("providers").is_array()) {
        for (const auto& row : registry.at("providers")) {
            if (row.is_object() &&
                row.value("provider_id", std::string{}) == provider_id) {
                provider = &row;
                break;
            }
        }
    }
    if (!provider) {
        record["registry_qualification_status"] = "NOT_QUALIFIED";
        record["license_status"] = "NOT_VERIFIED";
        record["geography_status"] = "NOT_VERIFIED";
        record["quality_status"] = "NOT_VERIFIED";
        return record;
    }

    record["license_status"] = provider->value("license_status", std::string{"NOT_VERIFIED"});
    record["geography_status"] = provider->value("geography_status", std::string{"NOT_VERIFIED"});
    const bool provider_qualified = provider_is_qualified(registry, provider_id);
    bool source_record_valid = record.value("data_class", std::string{}) == "REAL" &&
        record.contains("value") && record.at("value").is_number() &&
        std::isfinite(record.at("value").get<double>()) &&
        record.contains("event_timestamp_ms") && record.at("event_timestamp_ms").is_number_integer() &&
        record.contains("retrieved_at_ms") && record.at("retrieved_at_ms").is_number_integer();
    if (source_record_valid) {
        const auto event_ms = record.at("event_timestamp_ms").get<std::int64_t>();
        const auto retrieved_ms = record.at("retrieved_at_ms").get<std::int64_t>();
        constexpr std::int64_t kMaxEventAheadOfReceiveMs = 10000LL;
        source_record_valid = event_ms > 0 && retrieved_ms > 0 &&
            retrieved_ms + kMaxEventAheadOfReceiveMs >= event_ms;
    }
    if (record.contains("mapping_status") &&
        record.value("mapping_status", std::string{}) != "MATCHED") source_record_valid = false;
    const auto freshness = record.value("freshness_status", std::string{});
    if (freshness == "STALE" || freshness == "FUTURE_TIMESTAMP" ||
        freshness == "INVALID_TIMESTAMP" || freshness == "SOURCE_TIMESTAMP_UNAVAILABLE")
        source_record_valid = false;

    record["registry_qualification_status"] = provider_qualified ? "QUALIFIED" : "NOT_QUALIFIED";
    record["quality_status"] = provider_qualified && source_record_valid
        ? "VERIFIED_REAL" : "NOT_VERIFIED";
    return record;
}

inline bool record_matches_contract(const json& record, const json& contract) {
    if (!record.is_object() || !contract.is_object()) return false;

    // The contract is the canonical field specification, not a provider preference.
    // A fallback must match every identity dimension exactly.
    constexpr const char* identity_fields[] = {
        "canonical_asset_id", "market_scope", "field", "unit",
        "quote_currency", "interval", "methodology_id",
        "history_start_ms", "history_end_ms"
    };
    for (const char* field : identity_fields) {
        if (!record.contains(field) || !contract.contains(field) ||
            record.at(field).is_null() || contract.at(field).is_null() ||
            record.at(field) != contract.at(field)) return false;
    }

    // Derivatives are venue/contract-specific. A different exchange's funding or OI
    // series is not an equivalent fallback merely because the canonical asset and
    // interval match. Cross-venue aggregates need their own explicit market scope.
    if (record.value("market_scope", std::string{}) == "LINEAR_PERPETUAL") {
        if (!has_text(record, "source_instrument_scope") ||
            !has_text(contract, "source_instrument_scope") ||
            record.at("source_instrument_scope") != contract.at("source_instrument_scope"))
            return false;
    }
    return true;
}

inline bool fallback_equivalent(const json& primary, const json& candidate,
                                std::int64_t now_ms,
                                std::int64_t max_age_ms,
                                std::int64_t max_timestamp_skew_ms) {
    if (max_timestamp_skew_ms < 0 ||
        !record_is_usable(primary, now_ms, max_age_ms) ||
        !record_is_usable(candidate, now_ms, max_age_ms)) return false;

    if (primary.value("provider_id", std::string{}) ==
        candidate.value("provider_id", std::string{})) return false;

    if (!record_matches_contract(candidate, primary)) return false;

    const auto primary_ts = primary.at("event_timestamp_ms").get<std::int64_t>();
    const auto candidate_ts = candidate.at("event_timestamp_ms").get<std::int64_t>();
    const auto skew = primary_ts >= candidate_ts
        ? primary_ts - candidate_ts : candidate_ts - primary_ts;
    return skew <= max_timestamp_skew_ms;
}

inline std::optional<json> route_field(const json& records,
                                       const json& registry,
                                       const json& canonical_contract,
                                       std::int64_t now_ms,
                                       std::int64_t max_age_ms) {
    if (!records.is_array() || !canonical_contract.is_object() ||
        !has_text(canonical_contract, "preferred_provider_id")) return std::nullopt;

    const auto preferred_provider_id =
        canonical_contract.at("preferred_provider_id").get<std::string>();

    struct Candidate {
        int priority;
        json record;
    };
    std::vector<Candidate> candidates;

    for (const auto& record : records) {
        if (!record_matches_contract(record, canonical_contract)) continue;

        const auto provider_id = record.value("provider_id", std::string{});
        if (provider_id != preferred_provider_id &&
            !independence_pair_verified(registry, preferred_provider_id, provider_id)) continue;

        if (!provider_is_qualified(registry, provider_id) ||
            !record_is_usable(record, now_ms, max_age_ms)) continue;

        int priority = 1000000;
        for (const auto& provider : registry.at("providers")) {
            if (provider.value("provider_id", std::string{}) == provider_id) {
                priority = provider.value("priority", priority);
                break;
            }
        }
        candidates.push_back({priority, record});
    }

    if (candidates.empty()) return std::nullopt;
    std::stable_sort(candidates.begin(), candidates.end(),
        [](const Candidate& left, const Candidate& right) {
            if (left.priority != right.priority) return left.priority < right.priority;
            return left.record.value("event_timestamp_ms", std::int64_t{0}) >
                   right.record.value("event_timestamp_ms", std::int64_t{0});
        });
    return candidates.front().record;
}

// Reference-price federation decision. A PASS requires two independently verified,
// qualified non-exchange market-wide sources, complete nine-asset coverage, comparable USD
// observations, bounded timestamp skew and a gross-error sanity check. It does not calibrate
// the deviation bound or imply statistical independence of market returns.
inline json evaluate_reference_federation(const json& registry,
                                          const json& comparisons,
                                          const json& reference_a_provider,
                                          const json& reference_b_provider,
                                          const std::string& registry_id_a,
                                          const std::string& registry_id_b,
                                          double max_deviation_pct = 2.0,
                                          std::int64_t max_timestamp_skew_ms = 300000LL) {
    json reasons = json::array();
    constexpr std::size_t expected_assets = 9U;
    const auto live_complete = [](const json& provider) {
        if (!provider.is_object() || provider.value("status", std::string{}) != "LIVE") return false;
        const auto assets = provider.value("asset_count", std::size_t{0});
        return assets == expected_assets &&
               provider.value("valid_asset_count", std::size_t{0}) == assets &&
               provider.value("fresh_asset_count", std::size_t{0}) == assets;
    };
    const auto source_class = [&](const std::string& provider_id) {
        if (registry.is_object() && registry.contains("providers") &&
            registry.at("providers").is_array()) {
            for (const auto& provider : registry.at("providers")) {
                if (provider.is_object() &&
                    provider.value("provider_id", std::string{}) == provider_id)
                    return provider.value("source_class", std::string{});
            }
        }
        return std::string{};
    };
    const auto non_exchange_reference_source = [&](const std::string& provider_id) {
        const auto cls = source_class(provider_id);
        return cls.rfind("NON_EXCHANGE_", 0U) == 0U;
    };

    if (!live_complete(reference_a_provider)) reasons.push_back("REFERENCE_A_NOT_LIVE_COMPLETE_NINE_ASSETS");
    if (!live_complete(reference_b_provider)) reasons.push_back("REFERENCE_B_NOT_LIVE_COMPLETE_NINE_ASSETS");
    if (!provider_is_qualified(registry, registry_id_a)) reasons.push_back("REFERENCE_A_NOT_QUALIFIED");
    if (!provider_is_qualified(registry, registry_id_b)) reasons.push_back("REFERENCE_B_NOT_QUALIFIED");
    if (!non_exchange_reference_source(registry_id_a) ||
        !non_exchange_reference_source(registry_id_b))
        reasons.push_back("REFERENCE_PAIR_MUST_BE_NON_EXCHANGE_MARKET_WIDE_SOURCES");
    const bool independent = independent_reference_pair_qualified(
        registry, registry_id_a, registry_id_b);
    if (!independent) reasons.push_back("REFERENCE_SOURCE_INDEPENDENCE_NOT_VERIFIED");

    bool comparisons_ok = comparisons.is_array() && comparisons.size() == expected_assets;
    double worst = 0.0;
    std::vector<std::string> seen_assets;
    if (comparisons_ok) {
        for (const auto& comparison : comparisons) {
            if (!comparison.is_object() || !has_text(comparison, "canonical_id")) {
                comparisons_ok = false;
                continue;
            }
            const auto canonical_id = comparison.at("canonical_id").get<std::string>();
            if (std::find(seen_assets.begin(), seen_assets.end(), canonical_id) != seen_assets.end()) {
                comparisons_ok = false;
                continue;
            }
            seen_assets.push_back(canonical_id);

            const auto quote_a = comparison.value("quote_currency_a", std::string{});
            const auto quote_b = comparison.value("quote_currency_b", std::string{});
            if (quote_a != "USD" || quote_b != "USD" || quote_a != quote_b) {
                comparisons_ok = false;
                continue;
            }

            const auto skew = comparison.contains("timestamp_skew_ms")
                ? comparison.at("timestamp_skew_ms") : json(nullptr);
            if (!skew.is_number_integer() || skew.get<std::int64_t>() < 0 ||
                max_timestamp_skew_ms < 0 ||
                skew.get<std::int64_t>() > max_timestamp_skew_ms) {
                comparisons_ok = false;
                continue;
            }

            const auto deviation = comparison.contains("price_deviation_pct")
                ? comparison.at("price_deviation_pct") : json(nullptr);
            if (!deviation.is_number() || !std::isfinite(deviation.get<double>()) ||
                deviation.get<double>() < 0.0 ||
                deviation.get<double>() > max_deviation_pct) {
                comparisons_ok = false;
                continue;
            }
            worst = std::max(worst, deviation.get<double>());
        }
    }
    if (!comparisons_ok || seen_assets.size() != expected_assets)
        reasons.push_back("REFERENCE_COMPARISONS_MUST_COVER_NINE_UNIQUE_USD_ASSETS_WITH_VALID_TIME_ALIGNMENT_AND_DEVIATION");

    const bool pass = reasons.empty();
    return {
        {"status", pass ? "PASS" : "INCOMPLETE"},
        {"reasons", reasons},
        {"basis", {
            {"criterion", "two_independently_verified_non_exchange_reference_sources_with_complete_nine_asset_usd_coverage"},
            {"expected_asset_count", expected_assets},
            {"observed_asset_count", seen_assets.size()},
            {"max_deviation_pct_allowed", max_deviation_pct},
            {"worst_deviation_pct_observed", pass ? json(worst) : json(nullptr)},
            {"max_timestamp_skew_ms_allowed", max_timestamp_skew_ms},
            {"deviation_threshold_status", "GROSS_ERROR_SANITY_BOUND_NOT_STATISTICALLY_CALIBRATED"},
            {"independence_status", independent ? "PROVIDER_PIPELINE_INDEPENDENCE_VERIFIED" : "NOT_VERIFIED"},
            {"independence_scope", "PROVIDER_PIPELINE_AND_METHODOLOGY"},
            {"underlying_constituent_overlap_status", "NOT_VERIFIED"},
            {"statistical_independence_status", "NOT_CLAIMED"},
            {"methodology_evidence_freshness", "COINMETRICS_OFFICIAL_METHOD_DOCUMENT_LAST_REVISED_2021_REVIEW_REQUIRED"},
            {"owner_decision_reference", "owner-provider-use-2026-12-02"}
        }}
    };
}

inline json make_registry_summary(const json& registry, std::int64_t checked_at_ms) {
    json summary = json::array();
    if (registry.is_object() && registry.contains("providers") &&
        registry.at("providers").is_array()) {
        for (const auto& provider : registry.at("providers")) {
            if (!provider.is_object()) continue;
            const auto id = provider.value("provider_id", std::string{"UNKNOWN"});
            summary.push_back({
                {"provider_id", id},
                {"runtime_status", provider.value("runtime_status", std::string{"NOT_TESTED"})},
                {"free_tier_status", provider.value("free_tier_status", std::string{"NOT_VERIFIED"})},
                {"license_status", provider.value("license_status", std::string{"NOT_VERIFIED"})},
                {"geography_status", provider.value("geography_status", std::string{"NOT_VERIFIED"})},
                {"production_eligible", provider_is_qualified(registry, id)},
                {"checked_at_ms", checked_at_ms}
            });
        }
    }
    return {
        {"schema_version", "1.0.0"},
        {"artifact_type", "cfss_provider_capability_registry_v1"},
        {"checked_at_ms", checked_at_ms},
        {"providers", summary},
        {"independence_assessments", registry.value("independence_assessments",json::array())}
    };
}

} // namespace cfss::federation
