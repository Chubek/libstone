#pragma once
#include "../symbolic-exec/Expression.hpp"
#include "../sdk/Analysis.hpp"
#include <functional>
namespace wetstone::proof {
using Bindings=std::map<std::string,std::int64_t>;
using Domain=std::map<std::string,std::vector<std::int64_t>>;
struct Result {sdk::Status status=sdk::Status::Unknown;std::size_t checked=0;Bindings witness;};
inline Result finite_check(const Domain& domains,const std::function<std::optional<bool>(const Bindings&)>& property,std::size_t budget=100000){
    for(const auto& [k,d]:domains)if(d.empty())throw std::invalid_argument("empty domain");
    Result out;bool unknown=false;Bindings env;
    std::function<void(Domain::const_iterator)> run=[&](auto it){
        if(out.status==sdk::Status::Refuted)return;
        if(!budget){unknown=true;return;}
        if(it==domains.end()){--budget;++out.checked;auto b=property(env);
            if(!b)unknown=true;else if(!*b){out.status=sdk::Status::Refuted;out.witness=env;}return;}
        for(auto v:it->second){if(!budget){unknown=true;break;}env[it->first]=v;run(std::next(it));if(out.status==sdk::Status::Refuted)break;}
        env.erase(it->first);
    };
    run(domains.begin());if(out.status!=sdk::Status::Refuted&&!unknown)out.status=sdk::Status::Verified;
    return out;
}
inline Result check(const symbolic::Expr& expr,const Domain& domains,std::size_t budget=100000){
    return finite_check(domains,[&](const Bindings& env)->std::optional<bool>{auto v=symbolic::evaluate(expr,env);if(!v)return {};return *v!=0;},budget);
}
inline bool replay(const symbolic::Expr& expr,const Bindings& witness){auto v=symbolic::evaluate(expr,witness);return v&&!*v;}
}
