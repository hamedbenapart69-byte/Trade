#include "cfss/provider_federation.hpp"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>

namespace {
using json = nlohmann::json;

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

json registry() {
    return {
        {"providers", json::array({
            {{"provider_id","okx"},{"priority",10},{"runtime_status","LIVE"},
             {"free_tier_status","VERIFIED"},{"license_status","VERIFIED"},
             {"geography_status","VERIFIED"},{"production_eligible",true}},
            {{"provider_id","kucoin"},{"priority",20},{"runtime_status","LIVE"},
             {"free_tier_status","VERIFIED"},{"license_status","VERIFIED"},
             {"geography_status","VERIFIED"},{"production_eligible",true}},
            {{"provider_id","coinpaprika"},{"priority",30},{"runtime_status","LIVE"},
             {"free_tier_status","VERIFIED"},{"license_status","NOT_VERIFIED"},
             {"geography_status","NOT_VERIFIED"},{"production_eligible",false}},
            {{"provider_id","coinmarketcap_keyless"},{"priority",40},{"runtime_status","LIVE"},
             {"free_tier_status","VERIFIED"},{"license_status","NOT_VERIFIED"},
             {"geography_status","NOT_VERIFIED"},{"production_eligible",false}},
            {{"provider_id","coinmetrics_community"},{"priority",35},{"runtime_status","LIVE"},
             {"free_tier_status","VERIFIED"},{"license_status","NOT_VERIFIED"},
             {"geography_status","NOT_VERIFIED"},{"production_eligible",false}}
        })},
        {"independence_assessments",json::array({
            {{"provider_a","coinpaprika"},{"provider_b","coinmetrics_community"},
             {"status","NOT_VERIFIED"},{"methodology_id","not_run"},
             {"verification_evidence_id","NOT_AVAILABLE"}},
            {{"provider_a","okx"},{"provider_b","kucoin"},
             {"status","NOT_VERIFIED"},{"methodology_id","not_run"},
             {"verification_evidence_id","NOT_AVAILABLE"}}
        })}
    };
}

json record(const std::string& provider, const std::string& scope,
            const std::string& field, const std::string& unit,
            const std::string& interval, std::int64_t timestamp = 1000000) {
    return {
        {"provider_id",provider},
        {"canonical_asset_id","cfss:asset:BTC"},
        {"canonical_symbol","BTC"},
        {"market_scope",scope},
        {"field",field},
        {"value",65000.0},
        {"unit",unit},
        {"quote_currency","USDT"},
        {"interval",interval},
        {"methodology_id","public_linear_perpetual_v1"},
        {"history_start_ms",100000},
        {"history_end_ms",900000},
        {"event_timestamp_ms",timestamp},
        {"provider_timestamp_ms",timestamp},
        {"retrieved_at_ms",timestamp},
        {"coverage_ratio",1.0},
        {"missing_intervals",json::array()},
        {"duplicate_count",0},
        {"quality_status","VERIFIED_REAL"},
        {"data_class","REAL"},
        {"license_status","VERIFIED"},
        {"geography_status","VERIFIED"}
    };
}
}

int main() {
    constexpr std::int64_t now = 1001000;
    const auto approved = registry();

    auto okx_funding = record("okx","LINEAR_PERPETUAL","funding_rate","fraction","8h");
    auto kucoin_funding = record("kucoin","LINEAR_PERPETUAL","funding_rate","fraction","8h",1000100);
    // Canonical field scope is shared; venue-specific instrument identity remains explicit.
    okx_funding["provider_instrument_id"]="BTC-USDT-SWAP";
    okx_funding["source_instrument_scope"]="LINEAR_PERPETUAL:okx:BTC-USDT-SWAP";
    kucoin_funding["provider_instrument_id"]="XBTUSDTM";
    kucoin_funding["source_instrument_scope"]="LINEAR_PERPETUAL:kucoin:XBTUSDTM";
    require(!cfss::federation::fallback_equivalent(
                okx_funding,kucoin_funding,now,600000,300000),
            "cross-venue funding is not an equivalent fallback even when canonical asset and interval match");
    require(!cfss::federation::record_matches_contract(kucoin_funding,okx_funding),
            "cross-venue derivative records cannot satisfy the exact source instrument contract");
    auto same_instrument_other_adapter=kucoin_funding;
    same_instrument_other_adapter["provider_id"]="okx_secondary_adapter";
    same_instrument_other_adapter["source_instrument_scope"]=okx_funding["source_instrument_scope"];
    require(cfss::federation::fallback_equivalent(
                okx_funding,same_instrument_other_adapter,now,600000,300000),
            "same exact venue and instrument scope may be compared as an adapter fallback");

    auto spot_price = record("coinpaprika","MARKET_WIDE_SPOT","price","USD","ticker");
    spot_price["methodology_id"] = "aggregated_spot_v1";
    spot_price["license_status"] = "NOT_VERIFIED";
    spot_price["geography_status"] = "NOT_VERIFIED";
    auto index_price = record("okx","EXCHANGE_INDEX","price","USD","ticker");
    index_price["methodology_id"] = "exchange_index_v1";
    require(!cfss::federation::fallback_equivalent(
                spot_price,index_price,now,600000,300000),
            "spot aggregate and exchange index are not interchangeable fallback sources");

    auto cross_scope = kucoin_funding;
    cross_scope["market_scope"] = "MARKET_WIDE_SPOT";
    require(!cfss::federation::fallback_equivalent(
                okx_funding,cross_scope,now,600000,300000),
            "perpetual funding cannot fall back to a spot market record");

    auto wrong_unit = kucoin_funding;
    wrong_unit["unit"] = "percent";
    require(!cfss::federation::fallback_equivalent(
                okx_funding,wrong_unit,now,600000,300000),
            "unit mismatch rejects fallback");

    auto wrong_interval = kucoin_funding;
    wrong_interval["interval"] = "1h";
    require(!cfss::federation::fallback_equivalent(
                okx_funding,wrong_interval,now,600000,300000),
            "interval mismatch rejects fallback");

    auto wrong_method = kucoin_funding;
    wrong_method["methodology_id"] = "different_contract_multiplier_method";
    require(!cfss::federation::fallback_equivalent(
                okx_funding,wrong_method,now,600000,300000),
            "methodology mismatch rejects fallback");

    auto stale = kucoin_funding;
    stale["event_timestamp_ms"] = now - 700000;
    stale["provider_timestamp_ms"] = now - 700000;
    stale["retrieved_at_ms"] = now - 700000;
    require(!cfss::federation::fallback_equivalent(
                okx_funding,stale,now,600000,300000),
            "stale candidate is rejected");

    auto proxy = kucoin_funding;
    proxy["data_class"] = "PROXY";
    proxy["quality_status"] = "PROXY";
    require(!cfss::federation::fallback_equivalent(
                okx_funding,proxy,now,600000,300000),
            "proxy data cannot qualify as a real fallback");

    auto canonical_contract = okx_funding;
    canonical_contract["preferred_provider_id"] = "okx";
    auto candidate_records = json::array({spot_price,okx_funding,kucoin_funding});
    auto routed = cfss::federation::route_field(
        candidate_records,approved,canonical_contract,now,600000);
    require(routed.has_value() && routed->at("provider_id") == "okx",
            "field routing selects the highest-priority qualified provider");

    auto primary_outage_registry = approved;
    for (auto& provider : primary_outage_registry["providers"]) {
        if (provider["provider_id"] == "okx") provider["runtime_status"] = "UNAVAILABLE";
    }
    routed = cfss::federation::route_field(
        candidate_records,primary_outage_registry,canonical_contract,now,600000);
    require(!routed.has_value(),
            "primary outage cannot use a fallback before pair independence is verified");

    auto verified_fallback_registry = primary_outage_registry;
    verified_fallback_registry["independence_assessments"][1]["status"] = "VERIFIED_ACCEPTABLE";
    verified_fallback_registry["independence_assessments"][1]["methodology_id"] = "venue_constituent_and_contract_audit_v1";
    verified_fallback_registry["independence_assessments"][1]["verification_evidence_id"] = "fixture:okx-kucoin-independence";
    routed = cfss::federation::route_field(
        candidate_records,verified_fallback_registry,canonical_contract,now,600000);
    require(!routed.has_value(),
            "verified exchange independence does not make a different venue's funding series equivalent");
    auto mismatched_unit_records = json::array({wrong_unit});
    routed = cfss::federation::route_field(
        mismatched_unit_records,verified_fallback_registry,canonical_contract,now,600000);
    require(!routed.has_value(),
            "route_field rejects a fallback with a mismatched unit even when provider pair is approved");

    auto mismatched_method_records = json::array({wrong_method});
    routed = cfss::federation::route_field(
        mismatched_method_records,verified_fallback_registry,canonical_contract,now,600000);
    require(!routed.has_value(),
            "route_field rejects a fallback with a mismatched methodology");

    auto mismatched_scope = kucoin_funding;
    mismatched_scope["market_scope"] = "LINEAR_PERPETUAL:KUCOIN:XBTUSDTM";
    routed = cfss::federation::route_field(
        json::array({mismatched_scope}),verified_fallback_registry,canonical_contract,now,600000);
    require(!routed.has_value(),
            "route_field rejects a different venue/instrument scope even when the asset and field name match");

    auto no_pair_assessment = approved;
    no_pair_assessment["independence_assessments"][1]["status"] = "NOT_VERIFIED";
    require(cfss::federation::provider_is_qualified(no_pair_assessment,"okx"),
            "primary provider qualification must not depend on a secondary provider's independence assessment");
    auto attribution_registry = approved;
    for (auto& provider : attribution_registry["providers"]) {
        if (provider["provider_id"] == "okx") {
            provider["attribution_required"] = true;
            provider["attribution_delivery_status"] = "NOT_IMPLEMENTED";
        }
    }
    require(!cfss::federation::provider_is_qualified(attribution_registry, "okx"),
            "required source attribution blocks production qualification until delivered");
    for (auto& provider : attribution_registry["providers"]) {
        if (provider["provider_id"] == "okx")
            provider["attribution_delivery_status"] = "VERIFIED";
    }
    require(cfss::federation::provider_is_qualified(attribution_registry, "okx"),
            "provider qualifies after mandatory attribution delivery is verified");

    auto no_license_registry = approved;
    for (auto& provider : no_license_registry["providers"]) {
        if (provider["provider_id"] == "kucoin") {
            provider["license_status"] = "NOT_VERIFIED";
            provider["production_eligible"] = false;
        }
        if (provider["provider_id"] == "okx") {
            provider["license_status"] = "NOT_VERIFIED";
            provider["production_eligible"] = false;
        }
    }
    routed = cfss::federation::route_field(
        candidate_records,no_license_registry,canonical_contract,now,600000);
    require(!routed.has_value(),
            "router fails closed when no provider is fully qualified");

    auto bad_timestamp = okx_funding;
    bad_timestamp["event_timestamp_ms"] = now + 1;
    require(!cfss::federation::record_is_usable(bad_timestamp,now,600000),
            "future-dated provider observations are rejected");

    auto impossible_clock = okx_funding;
    impossible_clock["retrieved_at_ms"] = 999999;
    require(!cfss::federation::record_is_usable(impossible_clock,now,600000),
            "retrieval timestamp cannot precede the provider event timestamp");
    auto attribution_record = okx_funding;
    attribution_record["attribution_required"] = true;
    attribution_record["attribution_delivery_status"] = "NOT_IMPLEMENTED";
    require(!cfss::federation::record_is_usable(attribution_record, now, 600000),
            "record with required attribution not delivered is unusable");
    attribution_record["attribution_delivery_status"] = "VERIFIED";
    require(cfss::federation::record_is_usable(attribution_record, now, 600000),
            "record becomes usable after required attribution is verified");

    auto reference_registry=approved;
    for(auto& provider:reference_registry["providers"]) {
        const auto id=provider.value("provider_id",std::string{});
        if(id=="coinpaprika" || id=="coinmetrics_community") {
            provider["license_status"]="OWNER_ACCEPTED";
            provider["geography_status"]="OWNER_ACCEPTED";
            provider["production_eligible"]=true;
        }
    }
    reference_registry["owner_decisions"]=json::array({
        {{"decision_id","owner-reference-probe-test"},{"status","OWNER_ACCEPTED"},
         {"accepted_on","2026-12-03"},
         {"provider_ids",json::array({"coinpaprika","coinmetrics_community"})}}
    });
    auto raw_reference_record=record("coinpaprika","MARKET_WIDE_SPOT_AGGREGATE",
                                     "price_usd","USD","ticker",now-1000);
    raw_reference_record["quote_currency"]="USD";
    raw_reference_record["methodology_id"]="coinpaprika_spot_aggregate_v1";
    raw_reference_record["quality_status"]="REAL_SINGLE_SOURCE";
    raw_reference_record["license_status"]="NOT_VERIFIED";
    raw_reference_record["geography_status"]="NOT_VERIFIED";
    raw_reference_record["mapping_status"]="MATCHED";
    raw_reference_record["retrieved_at_ms"]=now;
    auto qualified_reference_record=cfss::federation::apply_registry_qualification(
        raw_reference_record,reference_registry);
    require(qualified_reference_record.value("quality_status",std::string{})=="NOT_VERIFIED" &&
            qualified_reference_record.value("registry_qualification_status",std::string{})=="NOT_QUALIFIED" &&
            !cfss::federation::record_is_usable(qualified_reference_record,now,600000),
            "owner-accepted source records remain blocked until license and geography are verified");

    auto unqualified_reference_record=raw_reference_record;
    unqualified_reference_record["provider_id"]="coinmarketcap_keyless";
    unqualified_reference_record=cfss::federation::apply_registry_qualification(
        unqualified_reference_record,reference_registry);
    require(unqualified_reference_record.value("quality_status",std::string{})=="NOT_VERIFIED" &&
            unqualified_reference_record.value("registry_qualification_status",std::string{})=="NOT_QUALIFIED" &&
            !cfss::federation::record_is_usable(unqualified_reference_record,now,600000),
            "keyless unqualified provider records remain unavailable to field routing");

    auto future_event_record=raw_reference_record;
    future_event_record["event_timestamp_ms"]=now+5000;
    future_event_record["retrieved_at_ms"]=now;
    future_event_record["freshness_status"]="FUTURE_TIMESTAMP";
    future_event_record=cfss::federation::apply_registry_qualification(
        future_event_record,reference_registry);
    require(future_event_record.value("quality_status",std::string{})=="NOT_VERIFIED" &&
            !cfss::federation::record_is_usable(future_event_record,now+6000,600000),
            "any source event timestamp later than its receive timestamp remains blocked; adapters must select a prior non-future sample");

    require(!cfss::federation::route_field(
                candidate_records,approved,okx_funding,now,600000).has_value(),
            "route_field fails closed when the canonical contract lacks a preferred provider id");

    require(!cfss::federation::independent_reference_pair_qualified(
                approved,"coinpaprika","coinmetrics_community"),
            "distinct provider names do not imply verified constituent independence");

    auto independent_registry=approved;
    for(auto& provider:independent_registry["providers"]) {
        const auto id=provider["provider_id"].get<std::string>();
        if(id=="coinpaprika" || id=="coinmetrics_community") {
            provider["runtime_status"]="LIVE";
            provider["free_tier_status"]="VERIFIED";
            provider["license_status"]="VERIFIED";
            provider["geography_status"]="VERIFIED";
            provider["production_eligible"]=true;
        }
    }
    independent_registry["independence_assessments"][0]["status"]="VERIFIED_ACCEPTABLE";
    independent_registry["independence_assessments"][0]["methodology_id"]="source_constituent_overlap_audit_v1";
    independent_registry["independence_assessments"][0]["verification_evidence_id"]="fixture:independence-audit";
    require(cfss::federation::independent_reference_pair_qualified(
                independent_registry,"coinpaprika","coinmetrics_community"),
            "a documented and evidenced acceptable independence assessment qualifies the pair");
    require(!cfss::federation::independent_reference_pair_qualified(
                independent_registry,"coinpaprika","coinpaprika"),
            "a provider cannot be independent from itself");

    const auto summary = cfss::federation::make_registry_summary(approved,now);
    require(summary.at("artifact_type") == "cfss_provider_capability_registry_v1" &&
            summary.at("providers").size() == 5U &&
            !summary.at("providers").at(2).at("production_eligible").get<bool>() &&
            !summary.at("providers").at(3).at("production_eligible").get<bool>() &&
            !summary.at("providers").at(4).at("production_eligible").get<bool>(),
            "unverified personal-use and keyless providers remain non-production candidates");

    // Owner decision (OWNER_ACCEPTED) is distinct from provider verification.
    {
        auto reg = registry();
        for (auto& provider : reg["providers"]) {
            if (provider.at("provider_id") == "coinpaprika") {
                provider["license_status"]="OWNER_ACCEPTED";
                provider["geography_status"]="OWNER_ACCEPTED";
                provider["production_eligible"]=true;
            }
        }
        require(!cfss::federation::provider_is_qualified(reg,"coinpaprika"),
                "OWNER_ACCEPTED without an owner_decisions entry cannot self-qualify a provider");
        reg["owner_decisions"]=json::array({
            {{"decision_id","owner-2026-12-02"},{"status","OWNER_ACCEPTED"},
             {"accepted_on","2026-12-02"},{"provider_ids",json::array({"coinpaprika"})}}});
        require(!cfss::federation::provider_is_qualified(reg,"coinpaprika"),
                "an explicit owner decision cannot replace verified provider license and geography");
        require(!cfss::federation::provider_is_qualified(reg,"coinmetrics_community"),
                "an owner decision applies only to the providers it names");
        reg["owner_decisions"][0]["status"]="PROPOSED";
        require(!cfss::federation::provider_is_qualified(reg,"coinpaprika"),
                "changing an owner decision status cannot affect provider qualification");
        reg["owner_decisions"][0]["status"]="OWNER_ACCEPTED";
        for (auto& provider : reg["providers"])
            if (provider.at("provider_id") == "coinpaprika") provider["runtime_status"]="NOT_TESTED";
        require(!cfss::federation::provider_is_qualified(reg,"coinpaprika"),
                "an owner decision never replaces the live runtime requirement");
        auto rec = record("coinpaprika","SPOT","price","USD","ticker");
        rec["license_status"]="OWNER_ACCEPTED"; rec["geography_status"]="OWNER_ACCEPTED";
        require(!cfss::federation::record_is_usable(rec,1000100,1000000),
                "owner-accepted records remain unusable without provider verification");
        rec["license_status"]="NOT_VERIFIED";
        require(!cfss::federation::record_is_usable(rec,1000100,1000000),
                "unverified licence records stay unusable");
    }

    // The committed registry: owner decisions do not replace license/geography verification.
    {
        std::ifstream in(CFSS_REGISTRY_PATH);
        require(static_cast<bool>(in),"committed provider registry is readable");
        const auto reg = json::parse(in);
        for (const char* id : {"okx","kucoin","coinpaprika","coinmetrics_community"})
            require(!cfss::federation::provider_is_qualified(reg,id),
                    "owner-accepted or blocked providers remain unqualified in the committed registry");
        for (const char* id : {"coingecko","cryptohftdata","coinmarketcap_keyless","coinlore","coinranking","binance_vision"})
            require(!cfss::federation::provider_is_qualified(reg,id),
                    "blocked or unevidenced providers do not qualify in the committed registry");
        for (const auto& provider : reg.at("providers")) {
            const auto id = provider.value("provider_id", std::string{});
            if (id == "coinpaprika") {
                require(provider.value("license_status", std::string{}) == "VERIFIED" &&
                        provider.value("license_scope", std::string{}) == "PERSONAL_NONCOMMERCIAL_ONLY" &&
                        provider.value("attribution_required", false) &&
                        provider.value("geography_status", std::string{}) == "NOT_VERIFIED" &&
                        !provider.value("production_eligible", true),
                        "CoinPaprika free-tier personal-use license is documented, but geography remains unverified");
            }
            if (id == "coinmetrics_community") {
                require(provider.value("license_status", std::string{}) == "NOT_VERIFIED" &&
                        provider.value("license_scope", std::string{}) == "NONCOMMERCIAL_ONLY" &&
                        provider.value("attribution_required", false) &&
                        provider.value("geography_status", std::string{}) == "NOT_VERIFIED" &&
                        !provider.value("production_eligible", true),
                        "Coin Metrics CC BY-NC terms are documented, but applicability to personal trading and geography remain unverified");
            }
        }
        require(!cfss::federation::independent_reference_pair_qualified(reg,"coinpaprika","coinmetrics_community"),
                "independent methodologies do not qualify an unverified provider pair");
        require(cfss::federation::independence_pair_verified(reg,"coinpaprika","coinmetrics_community"),
                "vendor-pipeline methodology independence remains a separate verified fact");
        const auto& reference_assessment = reg.at("independence_assessments").at(0);
        require(reference_assessment.value("assessment_scope",std::string{})=="PROVIDER_PIPELINE_INDEPENDENCE" &&
                reference_assessment.value("underlying_constituent_overlap_status",std::string{})=="NOT_VERIFIED" &&
                reference_assessment.value("statistical_independence_status",std::string{})=="NOT_CLAIMED",
                "vendor-pipeline independence must not be misrepresented as disjoint constituents or statistical independence");
        require(!cfss::federation::independent_reference_pair_qualified(reg,"okx","kucoin"),
                "OKX/KuCoin venue pair remains unqualified while geography/license evidence is unresolved");
        for (const auto& provider : reg.at("providers"))
            if (provider.value("license_status",std::string{})=="OWNER_ACCEPTED")
                require(provider.contains("provider_license_status"),
                        "owner-accepted providers retain the original provider-terms status");
    }

    // Reference-price federation must fail closed on quote mismatch or unverified source independence.
    {
        std::ifstream in(CFSS_REGISTRY_PATH);
        const auto reg = json::parse(in);
        const json live{{"status","LIVE"},{"asset_count",9},{"valid_asset_count",9},{"fresh_asset_count",9}};
        json cmp = json::array();
        for (int i = 0; i < 9; ++i) cmp.push_back({
            {"canonical_id", "test-asset-" + std::to_string(i)},
            {"price_deviation_pct", 0.2 + 0.05 * i},
            {"quote_currency_a","USD"},{"quote_currency_b","USD"},
            {"timestamp_skew_ms",1000}
        });
        auto unverified_reg=reg;
        for(auto& assessment:unverified_reg["independence_assessments"]) {
            const auto a=assessment.value("provider_a",std::string{});
            const auto b=assessment.value("provider_b",std::string{});
            if((a=="coinpaprika"&&b=="coinmetrics_community")||
               (a=="coinmetrics_community"&&b=="coinpaprika")) {
                assessment["status"]="NOT_VERIFIED";
                assessment["methodology_id"]="unverified_provider_pipeline_fixture";
                assessment["verification_evidence_id"]="NOT_AVAILABLE";
            }
        }
        const auto unverified = cfss::federation::evaluate_reference_federation(
            unverified_reg,cmp,live,live,"coinpaprika","coinmetrics_community");
        require(unverified.at("status")=="INCOMPLETE" &&
                unverified.at("basis").at("independence_status")=="NOT_VERIFIED",
                "a provider pair without verified pipeline evidence remains blocked");

        const auto verified_reg=reg;
        require(cfss::federation::independence_pair_verified(
                    verified_reg,"coinpaprika","coinmetrics_community"),
                "the committed registry carries verified vendor-pipeline methodology evidence");
        const auto blocked=cfss::federation::evaluate_reference_federation(
            verified_reg,cmp,live,live,"coinpaprika","coinmetrics_community");
        require(blocked.at("status")=="INCOMPLETE" &&
                blocked.at("basis").at("independence_status")=="PROVIDER_PIPELINE_INDEPENDENCE_VERIFIED" &&
                blocked.at("basis").at("provider_pair_qualification_status")=="BLOCKED" &&
                blocked.at("basis").at("underlying_constituent_overlap_status")=="NOT_VERIFIED" &&
                blocked.at("basis").at("statistical_independence_status")=="NOT_CLAIMED" &&
                std::find(blocked.at("reasons").begin(), blocked.at("reasons").end(), "REFERENCE_A_NOT_QUALIFIED") != blocked.at("reasons").end() &&
                std::find(blocked.at("reasons").begin(), blocked.at("reasons").end(), "REFERENCE_B_NOT_QUALIFIED") != blocked.at("reasons").end(),
                "methodology independence remains a verified fact while unqualified providers keep federation blocked");

        auto bad=cmp; bad[3]["price_deviation_pct"]=2.5;
        require(cfss::federation::evaluate_reference_federation(
            verified_reg,bad,live,live,"coinpaprika","coinmetrics_community").at("status")=="INCOMPLETE",
            "one asset above the sanity bound keeps federation INCOMPLETE");
        auto missing=cmp; missing[0]["price_deviation_pct"]=nullptr;
        require(cfss::federation::evaluate_reference_federation(
            verified_reg,missing,live,live,"coinpaprika","coinmetrics_community").at("status")=="INCOMPLETE",
            "a missing deviation keeps federation INCOMPLETE");
        auto quote_mismatch=cmp; quote_mismatch[0]["quote_currency_b"]="USDT";
        require(cfss::federation::evaluate_reference_federation(
            verified_reg,quote_mismatch,live,live,"coinpaprika","coinmetrics_community").at("status")=="INCOMPLETE",
            "USD and USDT comparisons cannot pass without an explicit verified conversion");
        auto quote_missing=cmp; quote_missing[0].erase("quote_currency_b");
        require(cfss::federation::evaluate_reference_federation(
            verified_reg,quote_missing,live,live,"coinpaprika","coinmetrics_community").at("status")=="INCOMPLETE",
            "a comparison without explicit quote currencies is not accepted");
        auto skewed=cmp; skewed[0]["timestamp_skew_ms"]=300001;
        require(cfss::federation::evaluate_reference_federation(
            verified_reg,skewed,live,live,"coinpaprika","coinmetrics_community").at("status")=="INCOMPLETE",
            "reference observations outside the registered timestamp alignment window are rejected");
        auto duplicate_asset=cmp; duplicate_asset[1]["canonical_id"]=duplicate_asset[0]["canonical_id"];
        require(cfss::federation::evaluate_reference_federation(
            verified_reg,duplicate_asset,live,live,"coinpaprika","coinmetrics_community").at("status")=="INCOMPLETE",
            "duplicate canonical assets cannot satisfy exact-nine reference coverage");
        auto short_coverage=cmp; short_coverage.erase(short_coverage.end()-1);
        require(cfss::federation::evaluate_reference_federation(
            verified_reg,short_coverage,live,live,"coinpaprika","coinmetrics_community").at("status")=="INCOMPLETE",
            "reference federation requires all nine canonical assets");
        require(cfss::federation::evaluate_reference_federation(
            verified_reg,cmp,live,live,"coinpaprika","okx").at("status")=="INCOMPLETE",
            "an exchange index cannot be substituted for a second non-exchange market-wide reference source");
        const json partial{{"status","LIVE"},{"asset_count",9},{"valid_asset_count",8},{"fresh_asset_count",9}};
        require(cfss::federation::evaluate_reference_federation(
            verified_reg,cmp,partial,live,"coinpaprika","coinmetrics_community").at("status")=="INCOMPLETE",
            "partial valid coverage keeps federation INCOMPLETE");
        require(cfss::federation::evaluate_reference_federation(
            verified_reg,cmp,live,live,"coingecko","coinmetrics_community").at("status")=="INCOMPLETE",
            "an unqualified provider keeps federation INCOMPLETE");
        require(cfss::federation::evaluate_reference_federation(
            verified_reg,json::array(),live,live,"coinpaprika","coinmetrics_community").at("status")=="INCOMPLETE",
            "no comparisons keeps federation INCOMPLETE");
    }

    std::cout << "PROVIDER_FEDERATION_TESTS=PASS cases=42 owner_decision_cases=7 registry_cases=6 federation_cases=24\n";
    return EXIT_SUCCESS;
}
