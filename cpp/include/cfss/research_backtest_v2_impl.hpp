#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <vector>
#include <nlohmann/json.hpp>

namespace cfss::research_backtest_v2 {
using Json = nlohmann::json;

struct Bar {
    std::int64_t ts{};
    double open{}, high{}, low{}, close{}, volume_base{}, turnover_quote{};
    std::string regime{"UNKNOWN"};
};
struct Funding {
    std::int64_t ts{};
    double rate{};
    int interval_hours{8};
    std::string data_class{"REAL"};
};
struct Candidate {
    std::string id, experiment_id, strategy_id, strategy_family, symbol, direction;
    std::int64_t registered_ms{}, signal_ms{}, model_fit_end_ms{}, expires_ms{};
    double stop{}, target{};
    std::string hypothesis, falsification, parameter_hash, confidence_status{"NOT_CALIBRATED"};
    double confidence_probability{-1.0};
    std::string regime{"UNKNOWN"}, data_class{"REAL"};
};
struct CostModel {
    std::string fee_basis{"UNRESOLVED"}, slippage_basis{"UNRESOLVED"}, slippage_model{"UNAVAILABLE"};
    double commission_rate{0.0004}, slippage_rate{0.0002};
};
struct Provenance {
    std::string provider_id, endpoint, license_status{"NOT_VERIFIED"}, geography_status{"NOT_VERIFIED"};
    bool production_eligible{false};
};
struct Input {
    std::string experiment_id, dataset_id, dataset_sha256, data_class{"UNKNOWN"};
    bool registry_verified{false}, trial_set_complete{false}, holdout_untouched{true};
    int effective_trial_count{};
    double risk_fraction{};
    std::int64_t holdout_start_ms{};
    CostModel costs;
    Provenance provenance;
    std::map<std::string, std::vector<Bar>> bars;
    std::map<std::string, std::vector<Funding>> funding;
    std::vector<Candidate> candidates;
    std::map<std::string, std::vector<double>> trial_returns;
};
struct Trade {
    std::string id, strategy_id, family, symbol, direction, regime, outcome, exit_reason;
    std::int64_t entry_ms{}, exit_ms{};
    double gross_return{}, gross_r{}, fees{}, slippage{}, funding_cost{};
    std::optional<double> net_return, net_r;
    std::string funding_status{"UNAVAILABLE"};
    std::optional<double> confidence_probability;
    std::string confidence_status{"NOT_CALIBRATED"};
};
struct Metrics {
    std::size_t trades{}, wins{}, losses{};
    std::optional<double> win_rate, profit_factor, expectancy_r, max_drawdown, sharpe;
    std::optional<double> dsr_z, pbo, brier;
    std::string return_basis{"GROSS_ONLY"}, dsr_status{"UNAVAILABLE"}, pbo_status{"UNAVAILABLE"};
    std::string brier_status{"NOT_CALIBRATED"};
};
struct StrategyReport {
    std::string strategy_id, family, gate_status{"NOT_EVALUATED"};
    Metrics metrics;
    std::map<std::string, Metrics> by_regime;
};
struct FoldReport {
    std::int64_t train_start_ms{}, test_start_ms{}, test_end_ms{};
    std::size_t candidates{}, trades{};
};
struct Report {
    std::string status{"ENGINEERING_REPORT_ONLY"}, experiment_id, dataset_id, data_class;
    std::string source_eligibility{"UNVERIFIED"}, cost_model_status{"UNRESOLVED"};
    std::string funding_status{"UNAVAILABLE"}, gate_status{"NOT_EVALUATED"};
    std::vector<FoldReport> folds;
    std::map<std::string, StrategyReport> strategies;
    std::map<std::string, Metrics> baselines;
    bool actionable{false}, trade_execution_allowed{false};
};

inline bool is_sha256(const std::string& s) {
    return s.size() == 64 && std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    });
}
inline std::optional<double> per_side_rate(const std::string& basis, double rate) {
    if (!std::isfinite(rate) || rate < 0.0) return std::nullopt;
    if (basis == "PER_SIDE") return rate;
    if (basis == "ROUND_TRIP") return rate / 2.0;
    return std::nullopt;
}
inline double mean(const std::vector<double>& v) {
    if (v.empty()) return 0.0;
    return std::accumulate(v.begin(), v.end(), 0.0) / static_cast<double>(v.size());
}
inline double sample_std(const std::vector<double>& v) {
    if (v.size() < 2) return 0.0;
    const double m = mean(v);
    double s = 0.0;
    for (double x : v) s += (x - m) * (x - m);
    return std::sqrt(s / static_cast<double>(v.size() - 1));
}
inline double sharpe(const std::vector<double>& v, double annualizer = 365.0) {
    const double sd = sample_std(v);
    return (v.size() < 2 || sd <= 0.0) ? 0.0 : mean(v) / sd * std::sqrt(annualizer);
}
inline double normal_cdf(double x) { return 0.5 * std::erfc(-x / std::sqrt(2.0)); }
inline double normal_inv(double p) {
    if (p <= 0.0 || p >= 1.0) throw std::invalid_argument("NORMAL_QUANTILE_DOMAIN");
    constexpr double a1=-3.969683028665376e+01,a2=2.209460984245205e+02,a3=-2.759285104469687e+02;
    constexpr double a4=1.383577518672690e+02,a5=-3.066479806614716e+01,a6=2.506628277459239e+00;
    constexpr double b1=-5.447609879822406e+01,b2=1.615858368580409e+02,b3=-1.556989798598866e+02;
    constexpr double b4=6.680131188771972e+01,b5=-1.328068155288572e+01;
    constexpr double c1=-7.784894002430293e-03,c2=-3.223964580411365e-01,c3=-2.400758277161838e+00;
    constexpr double c4=-2.549732539343734e+00,c5=4.374664141464968e+00,c6=2.938163982698783e+00;
    constexpr double d1=7.784695709041462e-03,d2=3.224671290700398e-01,d3=2.445134137142996e+00,d4=3.754408661907416e+00;
    constexpr double lo=0.02425, hi=1.0-lo;
    if (p < lo) {
        const double q=std::sqrt(-2.0*std::log(p));
        return (((((c1*q+c2)*q+c3)*q+c4)*q+c5)*q+c6)/((((d1*q+d2)*q+d3)*q+d4)*q+1.0);
    }
    if (p > hi) {
        const double q=std::sqrt(-2.0*std::log(1.0-p));
        return -(((((c1*q+c2)*q+c3)*q+c4)*q+c5)*q+c6)/((((d1*q+d2)*q+d3)*q+d4)*q+1.0);
    }
    const double q=p-0.5, r=q*q;
    return (((((a1*r+a2)*r+a3)*r+a4)*r+a5)*r+a6)*q/(((((b1*r+b2)*r+b3)*r+b4)*r+b5)*r+1.0);
}
inline std::optional<double> compute_dsr_z(const std::vector<double>& returns, int effective_trials) {
    if (returns.size() < 30 || effective_trials < 2) return std::nullopt;
    const double sd=sample_std(returns);
    if (sd <= 0.0) return std::nullopt;
    const double m=mean(returns), sr=m/sd*std::sqrt(365.0);
    double m3=0.0,m4=0.0;
    for (double x:returns) { const double z=(x-m)/sd; m3+=z*z*z; m4+=z*z*z*z; }
    const double n=static_cast<double>(returns.size());
    const double skew=m3/n, kurt=m4/n;
    const double variance=(1.0-skew*sr+((kurt-1.0)/4.0)*sr*sr)/(n-1.0);
    if (!std::isfinite(variance) || variance <= 0.0) return std::nullopt;
    constexpr double euler=0.5772156649015329;
    const double trials=static_cast<double>(effective_trials);
    const double expected=std::sqrt(variance)*((1.0-euler)*normal_inv(1.0-1.0/trials)+
        euler*normal_inv(1.0-1.0/(trials*std::exp(1.0))));
    return (sr-expected)/std::sqrt(variance);
}
inline std::optional<double> compute_pbo(const std::map<std::string,std::vector<double>>& trials,
                                         bool complete, int blocks=8) {
    if (!complete || trials.size()<4 || blocks<8) return std::nullopt;
    const std::size_t n=trials.begin()->second.size();
    if (n < static_cast<std::size_t>(blocks*4)) return std::nullopt;
    for (const auto& [id,v]:trials) { (void)id; if (v.size()!=n) return std::nullopt; }
    const std::size_t block=n/static_cast<std::size_t>(blocks);
    if (block==0) return std::nullopt;
    std::vector<std::string> ids; for (const auto& [id,v]:trials) { (void)v; ids.push_back(id); }
    std::size_t splits=0, overfit=0;
    const unsigned full=(1U<<static_cast<unsigned>(blocks))-1U;
    for (unsigned mask=0; mask<=full; ++mask) {
        if (std::popcount(mask)!=blocks/2) continue;
        ++splits;
        std::string best; double best_is=-std::numeric_limits<double>::infinity();
        for (const auto& id:ids) {
            std::vector<double> is;
            for (int b=0;b<blocks;++b) if ((mask&(1U<<static_cast<unsigned>(b)))!=0U)
                for (std::size_t j=static_cast<std::size_t>(b)*block;j<std::min(n,(static_cast<std::size_t>(b)+1U)*block);++j) is.push_back(trials.at(id)[j]);
            const double s=sharpe(is,1.0);
            if (s>best_is) { best_is=s; best=id; }
        }
        std::vector<std::pair<double,std::string>> oos;
        for (const auto& id:ids) {
            std::vector<double> values;
            for (int b=0;b<blocks;++b) if ((mask&(1U<<static_cast<unsigned>(b)))==0U)
                for (std::size_t j=static_cast<std::size_t>(b)*block;j<std::min(n,(static_cast<std::size_t>(b)+1U)*block);++j) values.push_back(trials.at(id)[j]);
            oos.emplace_back(sharpe(values,1.0),id);
        }
        std::sort(oos.begin(),oos.end(),[](const auto& a,const auto& b){return a.first<b.first;});
        auto it=std::find_if(oos.begin(),oos.end(),[&](const auto& x){return x.second==best;});
        if (it==oos.end()) continue;
        const double omega=(static_cast<double>(std::distance(oos.begin(),it))+1.0)/(static_cast<double>(oos.size())+1.0);
        const double lambda=std::log(omega/(1.0-omega));
        if (lambda<0.0) ++overfit;
    }
    if (splits==0) return std::nullopt;
    return static_cast<double>(overfit)/static_cast<double>(splits);
}
inline std::int64_t add_months(std::int64_t ms, int count) {
    using namespace std::chrono;
    const sys_time<milliseconds> t{milliseconds{ms}};
    const auto day=floor<days>(t);
    const year_month_day ymd{day};
    const auto ym=ymd.year()/ymd.month()+months{count};
    const auto d=std::min(unsigned(ymd.day()),unsigned((ym/last).day()));
    const auto tod=t-day;
    return duration_cast<milliseconds>((sys_days{ym.year()/ym.month()/std::chrono::day{d}}).time_since_epoch()+tod).count();
}
inline bool rejected_family(const std::string& family) {
    return family=="LRT" || family=="NMT" || family=="VTM";
}
inline void validate(const Input& x) {
    if (x.experiment_id.empty() || x.dataset_id.empty() || !is_sha256(x.dataset_sha256))
        throw std::invalid_argument("DATASET_OR_EXPERIMENT_ID_INVALID");
    if (!x.registry_verified) throw std::invalid_argument("EXPERIMENT_NOT_REGISTERED_OR_REGISTRY_INVALID");
    if (!x.holdout_untouched) throw std::invalid_argument("HOLDOUT_NOT_UNTOUCHED");
    if (!std::isfinite(x.risk_fraction) || x.risk_fraction<=0.0 || x.risk_fraction>1.0)
        throw std::invalid_argument("RISK_FRACTION_INVALID");
    for (const auto& [symbol,bars]:x.bars) {
        if (symbol.empty() || bars.size()<2) throw std::invalid_argument("BAR_SERIES_TOO_SHORT");
        for (std::size_t i=0;i<bars.size();++i) {
            const auto& b=bars[i];
            if (!std::isfinite(b.open)||!std::isfinite(b.high)||!std::isfinite(b.low)||!std::isfinite(b.close)||
                b.open<=0||b.high<=0||b.low<=0||b.close<=0||b.high<std::max({b.open,b.close,b.low})||
                b.low>std::min({b.open,b.close,b.high})||b.volume_base<0||b.turnover_quote<0)
                throw std::invalid_argument("BAR_SCHEMA_INVALID");
            if (i>0 && bars[i-1].ts>=b.ts) throw std::invalid_argument("BAR_TIMESTAMP_ORDER_INVALID");
        }
    }
    for (const auto& [symbol, fs] : x.funding) {
        if (!x.bars.contains(symbol)) throw std::invalid_argument("FUNDING_SYMBOL_WITHOUT_BARS");
        for (std::size_t i=0;i<fs.size();++i) {
            if (!std::isfinite(fs[i].rate) || fs[i].interval_hours!=8 ||
                (fs[i].data_class!="REAL" && fs[i].data_class!="PROXY"))
                throw std::invalid_argument("FUNDING_SCHEMA_INVALID");
            if (i>0 && fs[i-1].ts>=fs[i].ts)
                throw std::invalid_argument("FUNDING_TIMESTAMP_ORDER_INVALID");
        }
    }
    std::set<std::string> ids;
    for (const auto& c:x.candidates) {
        if (c.id.empty()||!ids.insert(c.id).second||c.experiment_id!=x.experiment_id||
            c.strategy_id.empty()||c.symbol.empty()||!x.bars.contains(c.symbol)||
            (c.direction!="LONG"&&c.direction!="SHORT")||c.registered_ms>c.signal_ms||
            c.model_fit_end_ms>c.signal_ms||c.expires_ms<=c.signal_ms||
            c.hypothesis.size()<20||c.falsification.size()<20||!is_sha256(c.parameter_hash)||
            (c.data_class!="REAL"&&c.data_class!="PROXY")||
            (c.confidence_status!="CALIBRATED"&&c.confidence_status!="NOT_CALIBRATED")||
            (c.confidence_status=="CALIBRATED"&&(c.confidence_probability<0.0||c.confidence_probability>1.0))||
            rejected_family(c.strategy_family))
            throw std::invalid_argument(rejected_family(c.strategy_family)?"REJECTED_STRATEGY_FAMILY":"CANDIDATE_SCHEMA_INVALID");
    }
}
inline bool funding_complete(const std::vector<Funding>& fs, std::int64_t entry, std::int64_t exit) {
    if (exit-entry < 8LL*60LL*60LL*1000LL) return true;
    std::vector<std::int64_t> ts;
    for (const auto& f:fs) if (f.ts>entry&&f.ts<=exit&&f.interval_hours==8&&
        std::isfinite(f.rate)&&(f.data_class=="REAL"||f.data_class=="PROXY")) ts.push_back(f.ts);
    std::sort(ts.begin(),ts.end());
    const auto expected=static_cast<std::size_t>((exit-entry)/(8LL*60LL*60LL*1000LL));
    if (ts.size()<expected) return false;
    for (std::size_t i=1;i<ts.size();++i) if (ts[i]-ts[i-1]>9LL*60LL*60LL*1000LL) return false;
    return true;
}
inline std::optional<Trade> simulate(const Input& x, const Candidate& c, std::int64_t end_ms) {
    const auto& bars=x.bars.at(c.symbol);
    auto it=std::upper_bound(bars.begin(),bars.end(),c.signal_ms,[](std::int64_t t,const Bar& b){return t<b.ts;});
    if (it==bars.end()||it->ts>=end_ms||it->ts>=c.expires_ms) return std::nullopt;
    const double entry=it->open;
    const bool is_long=c.direction=="LONG";
    if ((is_long&&(c.stop>=entry||c.target<=entry))||(!is_long&&(c.stop<=entry||c.target>=entry))) return std::nullopt;
    const double risk_pct=std::abs(entry-c.stop)/entry;
    if (risk_pct<=0.0) return std::nullopt;
    const auto entry_ms=it->ts;
    double exit=0.0; std::int64_t exit_ms=entry_ms; std::string reason="EXPIRY";
    for (;it!=bars.end()&&it->ts<end_ms&&it->ts<=c.expires_ms;++it) {
        const bool stop_hit=is_long?it->low<=c.stop:it->high>=c.stop;
        const bool target_hit=is_long?it->high>=c.target:it->low<=c.target;
        if (stop_hit) {
            exit=is_long?std::min(it->open,c.stop):std::max(it->open,c.stop);
            exit_ms=it->ts; reason="STOP_FIRST"; break;
        }
        if (target_hit) { exit=c.target; exit_ms=it->ts; reason="TARGET"; break; }
        exit=it->close; exit_ms=it->ts;
    }
    if (exit<=0.0) return std::nullopt;
    const double sign=is_long?1.0:-1.0;
    const double gross=sign*(exit-entry)/entry;
    const auto fee=per_side_rate(x.costs.fee_basis,x.costs.commission_rate);
    const auto slip=per_side_rate(x.costs.slippage_basis,x.costs.slippage_rate);
    const auto fit=x.funding.find(c.symbol);
    const std::vector<Funding> empty;
    const auto& fs=fit==x.funding.end()?empty:fit->second;
    const bool funding_ok=funding_complete(fs,entry_ms,exit_ms);
    double funding_cost=0.0;
    for (const auto& f:fs) if (f.ts>entry_ms&&f.ts<=exit_ms&&f.interval_hours==8&&
        std::isfinite(f.rate)&&(f.data_class=="REAL"||f.data_class=="PROXY")) funding_cost+=sign*f.rate;
    Trade t{};
    t.id=c.id;t.strategy_id=c.strategy_id;t.family=c.strategy_family;t.symbol=c.symbol;t.direction=c.direction;
    t.regime=c.regime;t.entry_ms=entry_ms;t.exit_ms=exit_ms;t.gross_return=gross;t.gross_r=gross/risk_pct;
    t.fees=fee?2.0*(*fee):0.0;t.slippage=slip?2.0*(*slip):0.0;t.funding_cost=funding_cost;
    t.funding_status=funding_ok?"COMPLETE":"INCOMPLETE";t.exit_reason=reason;
    t.outcome=gross>0.0?"WIN":"LOSS";t.confidence_status=c.confidence_status;
    if (c.confidence_status=="CALIBRATED") t.confidence_probability=c.confidence_probability;
    if (fee&&slip&&funding_ok) {
        const double net=gross-t.fees-t.slippage-funding_cost;
        t.net_return=net;t.net_r=net/risk_pct;t.outcome=net>0.0?"WIN":"LOSS";
    }
    return t;
}
inline Metrics summarize(const std::vector<Trade>& trades, double risk_fraction) {
    Metrics m{};m.trades=trades.size();if(trades.empty())return m;
    const bool net_ok=std::all_of(trades.begin(),trades.end(),[](const Trade&t){return t.net_return.has_value()&&t.net_r.has_value();});
    m.return_basis=net_ok?"NET":"GROSS_ONLY";
    double wins=0.0,losses=0.0,sum_r=0.0;std::vector<double> rs;
    std::map<std::int64_t,double> daily;
    std::vector<double> probs;std::vector<double> outcomes;
    for(const auto&t:trades){
        const double r=net_ok?*t.net_r:t.gross_r;
        const double ret=net_ok?*t.net_return:t.gross_return;
        rs.push_back(r);sum_r+=r;
        if(r>0.0){++m.wins;wins+=r;}else{++m.losses;losses+=std::abs(r);}
        const std::int64_t day=t.exit_ms/(24LL*60LL*60LL*1000LL);
        daily[day]+=ret*risk_fraction;
        if(t.confidence_probability&&t.confidence_status=="CALIBRATED"){probs.push_back(*t.confidence_probability);outcomes.push_back(ret>0.0?1.0:0.0);}
    }
    m.win_rate=static_cast<double>(m.wins)/static_cast<double>(m.trades);
    if(losses>0.0)m.profit_factor=wins/losses;
    m.expectancy_r=sum_r/static_cast<double>(m.trades);
    double equity=1.0,peak=1.0,dd=0.0;std::vector<double> daily_returns;
    for(const auto&[day,r]:daily){(void)day;equity*=1.0+r;peak=std::max(peak,equity);dd=std::max(dd,(peak-equity)/peak);daily_returns.push_back(r);}
    m.max_drawdown=dd;
    if(daily_returns.size()>=2)m.sharpe=sharpe(daily_returns);
    if(!probs.empty()){double b=0.0;for(std::size_t i=0;i<probs.size();++i)b+=(probs[i]-outcomes[i])*(probs[i]-outcomes[i]);m.brier=b/static_cast<double>(probs.size());m.brier_status="CALCULATED";}
    return m;
}
inline std::optional<double> compute_brier(const std::vector<Trade>& trades) {
    double sum=0.0;std::size_t n=0;
    for(const auto&t:trades)if(t.confidence_probability&&t.confidence_status=="CALIBRATED"){
        const double y=t.net_return.value_or(t.gross_return)>0.0?1.0:0.0;
        const double e=*t.confidence_probability-y;sum+=e*e;++n;
    }
    if(n==0)return std::nullopt;
    return sum/static_cast<double>(n);
}
inline std::vector<double> ema(const std::vector<double>& x,std::size_t period) {
    std::vector<double> out(x.size(),std::numeric_limits<double>::quiet_NaN());
    if(x.size()<period||period==0)return out;
    double seed=0.0;for(std::size_t i=0;i<period;++i)seed+=x[i];seed/=static_cast<double>(period);
    out[period-1]=seed;const double a=2.0/(static_cast<double>(period)+1.0);
    for(std::size_t i=period;i<x.size();++i)out[i]=a*x[i]+(1.0-a)*out[i-1];
    return out;
}
inline std::vector<double> rsi(const std::vector<double>& x,std::size_t period=14) {
    std::vector<double> out(x.size(),std::numeric_limits<double>::quiet_NaN());
    if(x.size()<=period)return out;
    double gain=0.0,loss=0.0;
    for(std::size_t i=1;i<=period;++i){const double d=x[i]-x[i-1];gain+=std::max(0.0,d);loss+=std::max(0.0,-d);}
    double ag=gain/static_cast<double>(period),al=loss/static_cast<double>(period);
    out[period]=al==0.0?100.0:100.0-100.0/(1.0+ag/al);
    for(std::size_t i=period+1;i<x.size();++i){const double d=x[i]-x[i-1];const double p=static_cast<double>(period);ag=(ag*(p-1.0)+std::max(0.0,d))/p;al=(al*(p-1.0)+std::max(0.0,-d))/p;out[i]=al==0.0?100.0:100.0-100.0/(1.0+ag/al);}
    return out;
}
inline Metrics summarize_returns(const std::vector<double>& returns) {
    Metrics m{};if(returns.empty())return m;
    m.trades=returns.size();double pos=0.0,neg=0.0,eq=1.0,peak=1.0,dd=0.0;
    for(double r:returns){if(r>0){++m.wins;pos+=r;}else{++m.losses;neg+=std::abs(r);}eq*=1.0+r;peak=std::max(peak,eq);dd=std::max(dd,(peak-eq)/peak);}
    m.win_rate=static_cast<double>(m.wins)/static_cast<double>(m.trades);if(neg>0)m.profit_factor=pos/neg;
    m.expectancy_r=mean(returns);m.max_drawdown=dd;if(returns.size()>1)m.sharpe=sharpe(returns);
    return m;
}
inline std::map<std::string,Metrics> baseline_metrics(const Input& x) {
    using DayMap=std::map<std::int64_t,double>;
    std::map<std::string,std::map<std::string,DayMap>> gross_by_symbol,net_by_symbol;
    std::map<std::string,bool> net_complete{{"EMA_CROSS",true},{"RSI_14_30_70",true},{"BUY_AND_HOLD",true}};
    const auto fee=per_side_rate(x.costs.fee_basis,x.costs.commission_rate);
    const auto slip=per_side_rate(x.costs.slippage_basis,x.costs.slippage_rate);
    const bool costs_ok=fee.has_value()&&slip.has_value()&&x.costs.slippage_model!="UNAVAILABLE";
    const double one_side_cost=costs_ok?(*fee+*slip):0.0;
    for(const auto&[symbol,bars]:x.bars){
        if(bars.size()<200)continue;
        std::vector<double> closes;for(const auto&b:bars)closes.push_back(b.close);
        const auto e50=ema(closes,50),e200=ema(closes,200),rv=rsi(closes,14);
        std::map<std::string,std::vector<double>> positions;
        positions["EMA_CROSS"].resize(bars.size(),0.0);
        positions["RSI_14_30_70"].resize(bars.size(),0.0);
        positions["BUY_AND_HOLD"].resize(bars.size(),1.0);
        for(std::size_t i=0;i<bars.size();++i){
            if(std::isfinite(e50[i])&&std::isfinite(e200[i]))positions["EMA_CROSS"][i]=e50[i]>e200[i]?1.0:-1.0;
            if(std::isfinite(rv[i]))positions["RSI_14_30_70"][i]=rv[i]<30.0?1.0:(rv[i]>70.0?-1.0:0.0);
        }
        const auto fit=x.funding.find(symbol);
        const std::vector<Funding> empty;
        const auto& fs=fit==x.funding.end()?empty:fit->second;
        for(const auto&[name,pos]:positions){
            for(std::size_t i=1;i<bars.size();++i){
                const double held=pos[i-1];
                const double prior=i>=2?pos[i-2]:0.0;
                const double gross=held*(bars[i].close/bars[i-1].close-1.0);
                const auto t0=bars[i-1].ts,t1=bars[i].ts;
                double funding_cost=0.0;
                for(const auto&f:fs)if(f.ts>t0&&f.ts<=t1&&f.interval_hours==8&&
                    std::isfinite(f.rate)&&(f.data_class=="REAL"||f.data_class=="PROXY"))
                    funding_cost+=held*f.rate;
                const bool funding_ok=funding_complete(fs,t0,t1);
                const auto day=bars[i].ts;
                gross_by_symbol[name][symbol][day]=gross;
                if(costs_ok&&funding_ok){
                    const double turnover=std::abs(held-prior);
                    net_by_symbol[name][symbol][day]=gross-turnover*one_side_cost-funding_cost;
                }else{
                    net_complete[name]=false;
                }
            }
            if(costs_ok&&!bars.empty()&&std::abs(pos.back())>0.0&&!net_by_symbol[name][symbol].empty()){
                const auto last_day=net_by_symbol[name][symbol].rbegin()->first;
                net_by_symbol[name][symbol][last_day]-=std::abs(pos.back())*one_side_cost;
            }
        }
    }
    std::map<std::string,Metrics> out;
    for(const auto&name:{"EMA_CROSS","RSI_14_30_70","BUY_AND_HOLD"}){
        std::map<std::int64_t,std::vector<double>> pooled;
        const bool use_net=costs_ok&&net_complete[name];
        const auto& source=use_net?net_by_symbol[name]:gross_by_symbol[name];
        for(const auto&[symbol,days]:source){(void)symbol;for(const auto&[ts,value]:days)pooled[ts].push_back(value);}
        std::vector<double> returns;for(const auto&[ts,values]:pooled){(void)ts;returns.push_back(mean(values));}
        out[name]=summarize_returns(returns);
        out[name].return_basis=use_net?(x.costs.slippage_model=="FIXED_PROXY"?"NET_PROXY_COSTS":"NET"):"GROSS_ONLY_COST_OR_FUNDING_UNAVAILABLE";
    }
    return out;
}
inline Report run(const Input& x) {
    validate(x);
    Report r{};r.experiment_id=x.experiment_id;r.dataset_id=x.dataset_id;r.data_class=x.data_class;
    const bool fee_ok=per_side_rate(x.costs.fee_basis,x.costs.commission_rate).has_value();
    const bool slip_ok=per_side_rate(x.costs.slippage_basis,x.costs.slippage_rate).has_value();
    const bool source_ok=x.provenance.production_eligible&&x.provenance.license_status=="VERIFIED"&&
        x.provenance.geography_status=="VERIFIED";
    r.source_eligibility=source_ok?"VERIFIED":"UNVERIFIED";
    r.cost_model_status=(fee_ok&&slip_ok&&x.costs.slippage_model!="UNAVAILABLE")?
        (x.costs.slippage_model=="FIXED_PROXY"?"RESOLVED_PROXY":"RESOLVED_MEASURED"):"UNRESOLVED";
    r.baselines=baseline_metrics(x);
    std::int64_t first=std::numeric_limits<std::int64_t>::max(),last=0;
    for(const auto&[symbol,bs]:x.bars){(void)symbol;first=std::min(first,bs.front().ts);last=std::max(last,bs.back().ts);}
    std::map<std::string,std::vector<Trade>> trades_by_strategy;
    std::set<std::string> seen;
    for(std::int64_t test_start=add_months(first,6);add_months(test_start,2)<=last;test_start=add_months(test_start,1)){
        const auto train_start=add_months(test_start,-6),test_end=add_months(test_start,2);
        FoldReport fold{train_start,test_start,test_end,0,0};
        for(const auto&candidate:x.candidates){
            if(candidate.registered_ms>test_start||candidate.model_fit_end_ms>test_start||
               candidate.signal_ms<test_start||candidate.signal_ms>=test_end||
               (x.holdout_start_ms>0&&candidate.signal_ms>=x.holdout_start_ms)||seen.contains(candidate.id))continue;
            ++fold.candidates;
            auto trade=simulate(x,candidate,test_end);
            if(trade){seen.insert(candidate.id);trades_by_strategy[candidate.strategy_id].push_back(*trade);++fold.trades;}
        }
        r.folds.push_back(fold);
    }
    for(auto&[id,trades]:trades_by_strategy){
        StrategyReport sr{};sr.strategy_id=id;sr.family=trades.empty()?"UNKNOWN":trades.front().family;
        sr.metrics=summarize(trades,x.risk_fraction);
        std::map<std::int64_t,double> daily;
        for(const auto&t:trades)if(t.net_return)
            daily[t.exit_ms/(24LL*60LL*60LL*1000LL)]+=*t.net_return*x.risk_fraction;
        std::vector<double> daily_returns;for(const auto&[day,value]:daily){(void)day;daily_returns.push_back(value);}
        sr.metrics.dsr_z=x.trial_set_complete?compute_dsr_z(daily_returns,x.effective_trial_count):std::nullopt;
        sr.metrics.dsr_status=sr.metrics.dsr_z?"CALCULATED":"UNAVAILABLE_TRIAL_SET_OR_RETURN_HISTORY";
        sr.metrics.pbo=compute_pbo(x.trial_returns,x.trial_set_complete);
        sr.metrics.pbo_status=sr.metrics.pbo?"CALCULATED":"UNAVAILABLE_INCOMPLETE_TRIAL_SET_OR_HISTORY";
        sr.metrics.brier=compute_brier(trades);sr.metrics.brier_status=sr.metrics.brier?"CALCULATED":"NOT_CALIBRATED";
        if(x.costs.slippage_model=="FIXED_PROXY"&&sr.metrics.return_basis=="NET")sr.metrics.return_basis="NET_PROXY_COSTS";
        std::map<std::string,std::vector<Trade>> by_regime;
        for(const auto&t:trades)by_regime[t.regime].push_back(t);
        for(const auto&[regime,values]:by_regime)sr.by_regime[regime]=summarize(values,x.risk_fraction);
        const bool net=sr.metrics.return_basis=="NET"||sr.metrics.return_basis=="NET_PROXY_COSTS";
        const bool metrics_available=net&&sr.metrics.win_rate&&sr.metrics.profit_factor&&sr.metrics.pbo&&sr.metrics.dsr_z;
        const bool prerequisites=source_ok&&x.data_class=="REAL"&&fee_ok&&slip_ok&&
            x.costs.slippage_model!="UNAVAILABLE"&&x.trial_set_complete&&
            std::all_of(trades.begin(),trades.end(),[](const Trade&t){return t.funding_status=="COMPLETE";});
        const bool pass=prerequisites&&metrics_available&&*sr.metrics.win_rate>0.50&&
            *sr.metrics.profit_factor>1.40&&*sr.metrics.pbo<0.40&&*sr.metrics.dsr_z>1.00;
        if(pass)sr.gate_status="PASS";
        else if(!prerequisites)sr.gate_status="BLOCKED";
        else if(!metrics_available)sr.gate_status="NOT_EVALUATED";
        else sr.gate_status="FAIL";
        r.strategies[id]=sr;
    }
    const bool any_pass=std::any_of(r.strategies.begin(),r.strategies.end(),[](const auto&kv){return kv.second.gate_status=="PASS";});
    const bool any_fail=std::any_of(r.strategies.begin(),r.strategies.end(),[](const auto&kv){return kv.second.gate_status=="FAIL";});
    const bool any_blocked=std::any_of(r.strategies.begin(),r.strategies.end(),[](const auto&kv){return kv.second.gate_status=="BLOCKED";});
    r.gate_status=any_pass?"PASS":(any_fail?"FAIL":(any_blocked?"BLOCKED":"NOT_EVALUATED"));
    bool funding_all=true;std::size_t trade_count=0;
    for(const auto&[id,values]:trades_by_strategy){(void)id;trade_count+=values.size();
        if(!std::all_of(values.begin(),values.end(),[](const Trade&t){return t.funding_status=="COMPLETE";}))funding_all=false;}
    r.funding_status=trade_count==0?"NO_TRADES":(funding_all?"COMPLETE":"PARTIAL_OR_UNAVAILABLE");
    r.status=any_pass?"RESEARCH_GATE_PASS":(any_fail?"RESEARCH_GATE_FAIL":(any_blocked?"BLOCKED_BY_PREREQUISITE":"NOT_EVALUATED"));
    r.actionable=false;r.trade_execution_allowed=false;
    return r;
}
inline Json metrics_json(const Metrics&m){
    auto opt=[](const std::optional<double>&v)->Json{return v?Json(*v):Json("UNAVAILABLE");};
    return Json{{"trades",m.trades},{"wins",m.wins},{"losses",m.losses},{"win_rate",opt(m.win_rate)},
        {"profit_factor",opt(m.profit_factor)},{"expectancy_r",opt(m.expectancy_r)},{"max_drawdown",opt(m.max_drawdown)},
        {"sharpe",opt(m.sharpe)},{"dsr_z",opt(m.dsr_z)},{"dsr_status",m.dsr_status},{"pbo",opt(m.pbo)},
        {"pbo_status",m.pbo_status},{"brier",opt(m.brier)},{"brier_status",m.brier_status},{"return_basis",m.return_basis}};
}
inline Json to_json(const Report&r){
    Json folds=Json::array(),strategies=Json::object(),baselines=Json::object();
    for(const auto&f:r.folds)folds.push_back({{"train_start_ms",f.train_start_ms},{"test_start_ms",f.test_start_ms},{"test_end_ms",f.test_end_ms},{"candidate_count",f.candidates},{"trade_count",f.trades}});
    for(const auto&[id,s]:r.strategies){Json regimes=Json::object();for(const auto&[reg,m]:s.by_regime)regimes[reg]=metrics_json(m);strategies[id]={{"strategy_family",s.family},{"gate_status",s.gate_status},{"metrics",metrics_json(s.metrics)},{"by_regime",regimes}};}
    for(const auto&[id,m]:r.baselines)baselines[id]=metrics_json(m);
    return Json{{"schema_version","2.0.0"},{"artifact_type","cfss_research_backtest_report_v2"},{"status",r.status},
        {"experiment_id",r.experiment_id},{"dataset_id",r.dataset_id},{"data_class",r.data_class},
        {"source_eligibility",r.source_eligibility},{"cost_model_status",r.cost_model_status},{"funding_status",r.funding_status},
        {"walk_forward",{{"train_months",6},{"test_months",2},{"step_months",1},{"chronological",true},{"holdout","UNTOUCHED_NOT_EVALUATED"}}},
        {"folds",folds},{"strategies",strategies},{"baselines",baselines},{"gate_status",r.gate_status},
        {"gate_criteria",{{"oos_win_rate_min_exclusive",0.50},{"profit_factor_min_exclusive",1.40},{"pbo_max_exclusive",0.40},{"dsr_z_min_exclusive",1.00}}},
        {"actionable",false},{"trade_execution_allowed",false},
        {"limitations",{"Backtest output never enables signals or executes orders","Source eligibility must be VERIFIED before any strategy gate can pass","Fee and slippage basis must be explicit; unresolved basis blocks net metrics","Funding is signed by direction and requires complete timestamped observations","PBO requires a complete same-scope trial return matrix; no cross-family pooling","DSR requires a complete trial set, an effective trial count and at least 30 daily OOS returns","Brier requires calibrated probabilities; uncalibrated confidence remains NOT_CALIBRATED","Baselines include fees, slippage and funding only when all required inputs are complete; otherwise they are explicitly gross-only"}}};
}
} // namespace cfss::research_backtest_v2
