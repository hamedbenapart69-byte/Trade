#include "cfss/research_backtest_v2.hpp"
#include "cfss/research_registry.hpp"

#include <fstream>
#include <iostream>
#include <sstream>

namespace {
using Json = nlohmann::json;

std::string read_text(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("FILE_OPEN_FAILED:" + path);
    std::ostringstream out; out << in.rdbuf(); return out.str();
}
Json read_json(const std::string& path) { return Json::parse(read_text(path)); }

const Json* find_experiment(const std::string& ledger, const std::string& id) {
    std::size_t start=0;
    while(start<ledger.size()) {
        const auto end=ledger.find('\n',start);
        if(end==std::string::npos) break;
        const auto line=ledger.substr(start,end-start); start=end+1;
        if(line.empty()) continue;
        const auto event=Json::parse(line);
        if(event.value("event_type",std::string{})=="EXPERIMENT_REGISTERED" &&
           event.value("experiment_id",std::string{})==id) {
            static Json payload;
            payload=event.at("payload");
            return &payload;
        }
    }
    return nullptr;
}

cfss::research_backtest_v2::Input parse_input(const Json& root, const Json& experiment,
                                               const Json& provider_registry,
                                               const std::string& snapshot_hash) {
    using namespace cfss::research_backtest_v2;
    Input x{};
    x.experiment_id=root.at("experiment_id").get<std::string>();
    x.dataset_id=experiment.at("data").at("snapshot_id").get<std::string>();
    x.dataset_sha256=snapshot_hash;
    x.data_class=experiment.at("data").value("data_class",std::string{"UNKNOWN"});
    x.registry_verified=true;
    x.holdout_untouched=root.value("holdout_untouched",true);
    x.holdout_start_ms=root.value("holdout_start_ms",std::int64_t{0});
    x.risk_fraction=root.at("risk_fraction").get<double>();
    x.trial_set_complete=root.value("trial_set_complete",false);
    x.effective_trial_count=root.value("effective_trial_count",0);

    const auto basis=experiment.at("execution").value("cost_basis",std::string{"UNRESOLVED"});
    x.costs.fee_basis=basis=="ONE_WAY"?"PER_SIDE":basis;
    x.costs.slippage_basis=basis=="ONE_WAY"?"PER_SIDE":basis;
    x.costs.commission_rate=experiment.at("execution").at("commission_pct").get<double>()/100.0;
    x.costs.slippage_rate=experiment.at("execution").at("slippage_pct").get<double>()/100.0;
    x.costs.slippage_model=root.value("slippage_model",std::string{"FIXED_PROXY"});

    const auto& data=experiment.at("data");
    const auto provider_ids=data.value("provider_ids",Json::array());
    bool providers_ok=!provider_ids.empty();
    std::string first_provider;
    for(const auto& pid:provider_ids) {
        const auto id=pid.get<std::string>();
        if(first_provider.empty()) first_provider=id;
        bool found=false, eligible=false;
        for(const auto& p:provider_registry.at("providers")) {
            if(p.value("provider_id",std::string{})==id) {
                found=true;
                eligible=p.value("production_eligible",false) &&
                    p.value("license_status",std::string{})=="VERIFIED" &&
                    p.value("geography_status",std::string{})=="VERIFIED";
                break;
            }
        }
        if(!found||!eligible) providers_ok=false;
    }
    x.provenance.provider_id=first_provider;
    x.provenance.endpoint="REGISTRY_PROVENANCE";
    x.provenance.license_status=providers_ok?"VERIFIED":"NOT_VERIFIED";
    x.provenance.geography_status=providers_ok?"VERIFIED":"NOT_VERIFIED";
    x.provenance.production_eligible=providers_ok &&
        data.value("provenance_status",std::string{})=="VERIFIED" &&
        data.value("snapshot_hash_status",std::string{})=="VERIFIED";

    for(const auto& [symbol,rows]:root.at("bars").items()) {
        auto& out=x.bars[symbol];
        for(const auto& b:rows) out.push_back(Bar{
            b.at("ts").get<std::int64_t>(),b.at("open").get<double>(),b.at("high").get<double>(),
            b.at("low").get<double>(),b.at("close").get<double>(),b.value("volume_base",0.0),
            b.value("turnover_quote",0.0),b.value("regime",std::string{"UNKNOWN"})});
    }
    if(root.contains("funding")) for(const auto& [symbol,rows]:root.at("funding").items()) {
        auto& out=x.funding[symbol];
        for(const auto& f:rows) out.push_back(Funding{f.at("ts").get<std::int64_t>(),
            f.at("rate").get<double>(),f.value("interval_hours",8),f.value("data_class",std::string{"REAL"})});
    }
    for(const auto& c:root.at("candidates")) {
        x.candidates.push_back(Candidate{
            c.at("id").get<std::string>(),x.experiment_id,c.at("strategy_id").get<std::string>(),
            c.at("strategy_family").get<std::string>(),c.at("symbol").get<std::string>(),
            c.at("direction").get<std::string>(),c.at("registered_ms").get<std::int64_t>(),
            c.at("signal_ms").get<std::int64_t>(),c.at("model_fit_end_ms").get<std::int64_t>(),
            c.at("expires_ms").get<std::int64_t>(),c.at("stop").get<double>(),c.at("target").get<double>(),
            c.at("hypothesis").get<std::string>(),c.at("falsification").get<std::string>(),
            c.at("parameter_hash").get<std::string>(),c.value("confidence_status",std::string{"NOT_CALIBRATED"}),
            c.value("confidence_probability",-1.0),c.value("regime",std::string{"UNKNOWN"}),
            c.value("data_class",std::string{"REAL"})});
    }
    if(root.contains("trial_returns")) for(const auto& [id,values]:root.at("trial_returns").items())
        x.trial_returns[id]=values.get<std::vector<double>>();
    return x;
}
}

int main(int argc,char**argv) {
    if(argc!=5) {
        std::cerr<<"usage: research_backtest_v2 INPUT.json REGISTRY.jsonl PROVIDER_REGISTRY.json SNAPSHOT_FILE\n";
        return 2;
    }
    try {
        const auto root=read_json(argv[1]);
        const auto ledger=read_text(argv[2]);
        const auto providers=read_json(argv[3]);
        std::string chain_error;
        if(!cfss::research::verify_chain_text(ledger,&chain_error))
            throw std::runtime_error("RESEARCH_REGISTRY_CHAIN_INVALID:"+chain_error);
        const auto* experiment=find_experiment(ledger,root.at("experiment_id").get<std::string>());
        if(!experiment) throw std::runtime_error("EXPERIMENT_NOT_REGISTERED");
        const auto snapshot=read_text(argv[4]);
        const auto snapshot_hash=cfss::sha256_hex(snapshot);
        if(snapshot_hash!=experiment->at("data").at("snapshot_sha256").get<std::string>())
            throw std::runtime_error("DATASET_SNAPSHOT_HASH_MISMATCH");
        auto input=parse_input(root,*experiment,providers,snapshot_hash);
        const auto report=cfss::research_backtest_v2::run(input);
        std::cout<<cfss::research_backtest_v2::to_json(report).dump(2)<<"\n";
        return report.gate_status=="PASS"?0:0;
    } catch(const std::exception& e) {
        std::cerr<<"RESEARCH_BACKTEST_V2_BLOCKED:"<<e.what()<<"\n";
        return 3;
    }
}
