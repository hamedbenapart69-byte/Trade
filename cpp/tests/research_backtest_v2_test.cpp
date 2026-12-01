#include "cfss/research_backtest_v2.hpp"
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace {
int failures=0;
void check(bool ok,const std::string&name){if(!ok){++failures;std::cerr<<"FAIL "<<name<<"\n";}}
cfss::research_backtest_v2::Input fixture(const std::string&direction){
    using namespace cfss::research_backtest_v2;
    Input x{};x.experiment_id="CSRS-EXP-TEST";x.dataset_id="FIXTURE";x.dataset_sha256=std::string(64,'b');
    x.data_class="REAL";x.registry_verified=true;x.holdout_untouched=true;x.holdout_start_ms=1768000000000LL;
    x.risk_fraction=0.01;x.trial_set_complete=false;x.effective_trial_count=0;
    x.costs.fee_basis="PER_SIDE";x.costs.slippage_basis="PER_SIDE";x.costs.slippage_model="FIXED_PROXY";
    x.costs.commission_rate=0.0004;x.costs.slippage_rate=0.0002;
    x.provenance.provider_id="fixture";x.provenance.license_status="NOT_VERIFIED";
    x.provenance.geography_status="NOT_VERIFIED";x.provenance.production_eligible=false;
    const std::int64_t start=1735689600000LL,day=86400000LL,hour=3600000LL;
    auto& bars=x.bars["BTCUSDT"];
    for(int i=0;i<420;++i){
        const double close=100.0*std::pow(1.001,static_cast<double>(i));
        const double open=i==0?100.0:bars.back().close;
        bars.push_back(Bar{start+static_cast<std::int64_t>(i)*day,open,std::max(open,close)*1.01,
            std::min(open,close)*0.99,close,1000.0,100000.0,"TREND"});
        for(int h=0;h<3;++h)x.funding["BTCUSDT"].push_back(Funding{
            start+static_cast<std::int64_t>(i)*day+static_cast<std::int64_t>(h+1)*8*hour,0.0001,8,"REAL"});
    }
    const double entry=bars[201].open;
    Candidate c{};c.id="candidate-1";c.experiment_id=x.experiment_id;c.strategy_id="CSRS_1";
    c.strategy_family="CROSS_SECTIONAL_RELATIVE_STRENGTH";c.symbol="BTCUSDT";c.direction=direction;
    c.registered_ms=bars[10].ts;c.signal_ms=bars[200].ts;c.model_fit_end_ms=bars[180].ts;
    c.expires_ms=bars[230].ts;c.stop=direction=="LONG"?entry*0.98:entry*1.02;
    c.target=direction=="LONG"?entry*1.02:entry*0.98;
    c.hypothesis="Cross-sectional excess returns persist after volatility normalization";
    c.falsification="Net out-of-sample spread is non-positive after funding and transaction costs";
    c.parameter_hash=std::string(64,'a');c.confidence_status="NOT_CALIBRATED";
    c.regime="TREND";c.data_class="REAL";x.candidates.push_back(c);
    return x;
}
}
int main(){
    using namespace cfss::research_backtest_v2;
    auto long_input=fixture("LONG");
    const auto long_trade=simulate(long_input,long_input.candidates.front(),add_months(long_input.bars.at("BTCUSDT").front().ts,8));
    check(long_trade.has_value(),"long_trade_simulated");
    if(long_trade){
        check(long_trade->funding_cost>0.0,"positive_funding_is_long_cost");
        check(long_trade->net_return.has_value(),"net_return_when_cost_and_funding_complete");
    }
    auto short_input=fixture("SHORT");
    const auto short_trade=simulate(short_input,short_input.candidates.front(),add_months(short_input.bars.at("BTCUSDT").front().ts,8));
    check(short_trade.has_value(),"short_trade_simulated");
    if(short_trade)check(short_trade->funding_cost<0.0,"positive_funding_is_short_credit");

    auto report=run(long_input);
    check(report.strategies.contains("CSRS_1"),"strategy_report_present");
    check(report.gate_status!="PASS","unverified_source_cannot_pass");
    check(report.baselines.contains("EMA_CROSS"),"ema_baseline_present");
    check(report.baselines.contains("RSI_14_30_70"),"rsi_baseline_present");
    check(report.baselines.contains("BUY_AND_HOLD"),"buy_hold_baseline_present");

    auto bad=long_input;bad.candidates.front().strategy_family="LRT";
    bool rejected=false;try{(void)run(bad);}catch(const std::invalid_argument&){rejected=true;}
    check(rejected,"rejected_family_blocked");

    std::map<std::string,std::vector<double>> trials;
    for(int s=0;s<4;++s){std::vector<double> v;for(int i=0;i<64;++i)v.push_back(0.001*(s+1)+0.0001*std::sin(static_cast<double>(i+s)));trials["T"+std::to_string(s)]=v;}
    check(compute_pbo(trials,true).has_value(),"pbo_computed_for_complete_trial_matrix");
    check(!compute_pbo(trials,false).has_value(),"pbo_unavailable_for_incomplete_trial_set");
    std::vector<double> returns;for(int i=0;i<60;++i)returns.push_back(0.001+0.01*std::sin(static_cast<double>(i)));
    check(compute_dsr_z(returns,8).has_value(),"dsr_z_computed_with_effective_trials");
    check(!compute_dsr_z(returns,1).has_value(),"dsr_unavailable_without_multiple_testing_scope");
    check(!compute_brier({}).has_value(),"brier_unavailable_without_calibrated_predictions");

    if(failures){std::cerr<<failures<<" research_backtest_v2 tests failed\n";return 1;}
    std::cout<<"research_backtest_v2 tests passed\n";return 0;
}
