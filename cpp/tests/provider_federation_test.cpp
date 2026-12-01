#include "cfss/provider_federation.hpp"

#include <cstdlib>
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
    const json malformed_quotes = {{"quotes", json::array({1,2,3})}};
    require(cfss::federation::object_member_or_empty(malformed_quotes,"quotes").is_object() &&
            cfss::federation::object_member_or_empty(malformed_quotes,"quotes").empty(),
            "array-valued nested quote payload safely becomes an empty object");
    const json null_quotes = {{"quotes", nullptr}};
    require(cfss::federation::object_member_or_empty(null_quotes,"quotes").is_object(),
            "null nested quote payload safely becomes an empty object");
    const json scalar_parent = json::array({1,2});
    require(cfss::federation::object_member_or_empty(scalar_parent,"quotes").is_object(),
            "non-object provider row safely becomes an empty object");
    const json valid_quotes = {{"quotes", {{"USD", {{"price", 42.0}}}}}};
    const auto valid_quote = cfss::federation::object_member_or_empty(
        cfss::federation::object_member_or_empty(valid_quotes,"quotes"),"USD");
    require(valid_quote.is_object() && valid_quote.value("price",0.0)==42.0,
            "valid nested quote payload remains accessible");
    constexpr std::int64_t now = 1001000;
    const auto approved = registry();

    const auto okx_funding = record("okx","USDT_PERPETUAL","funding_rate","fraction","8h");
    const auto kucoin_funding = record("kucoin","USDT_PERPETUAL","funding_rate","fraction","8h",1000100);
    require(cfss::federation::fallback_equivalent(
                okx_funding,kucoin_funding,now,600000,300000),
            "same canonical asset, perpetual scope, funding field, unit and interval permits equivalent fallback");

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
    stale["history_end_ms"] = now - 700000;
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

    auto candidate_records = json::array({spot_price,okx_funding,kucoin_funding});
    auto routed = cfss::federation::route_field(
        candidate_records,approved,"cfss:asset:BTC","USDT_PERPETUAL",
        "funding_rate","8h",now,600000);
    require(routed.has_value() && routed->at("provider_id") == "okx",
            "field routing selects the highest-priority qualified provider");

    auto primary_outage_registry = approved;
    for (auto& provider : primary_outage_registry["providers"]) {
        if (provider["provider_id"] == "okx") provider["runtime_status"] = "UNAVAILABLE";
    }
    routed = cfss::federation::route_field(
        candidate_records,primary_outage_registry,"cfss:asset:BTC","USDT_PERPETUAL",
        "funding_rate","8h",now,600000);
    require(routed.has_value() && routed->at("provider_id") == "kucoin",
            "primary provider outage isolates failure and selects qualified independent fallback");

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
        candidate_records,no_license_registry,"cfss:asset:BTC","USDT_PERPETUAL",
        "funding_rate","8h",now,600000);
    require(!routed.has_value(),
            "router fails closed when no provider is fully qualified");

    auto bad_timestamp = okx_funding;
    bad_timestamp["event_timestamp_ms"] = now + 1;
    require(!cfss::federation::record_is_usable(bad_timestamp,now,600000),
            "future-dated provider observations are rejected");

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

    std::cout << "PROVIDER_FEDERATION_TESTS=PASS cases=20\n";
    return EXIT_SUCCESS;
}
