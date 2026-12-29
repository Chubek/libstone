#pragma once
#include "Extract.hpp"
namespace Henpeck::extraction {
// Generic proof-carrying evaluation, including dependent Pi applications,
// Sigma projections already represented as terms, and FHI1 constructor data.
// The normal value and the equality certificate are independently portable.
struct NormalForm {
    std::string value;
    std::string identity;
};
namespace normalize_detail {
template<class Checker>
inline std::pair<Expr,Expr> application(const Checker& checker,const Expr& term,const std::vector<Expr>& args,Budget& b){
    bounded(args.size()<=b.limits().nodes,"application argument limit");
    auto applied=term;
    for(const auto& arg:args){b.tick();applied=dt::app(applied,arg);}
    auto local=b.limits();local.steps=(local.steps-b.used())/2;
    auto type=checker.infer_closed(applied,local);
    b.tick(local.steps);
    return {applied,type};
}
}
inline NormalForm normal_form(const dt::CheckedTerm& t,const std::vector<Expr>& args={},Limits limits={}){
    Budget b(limits);dt::Checker checker;
    auto application=normalize_detail::application(checker,t.term(),args,b);
    auto type=dt::normalize(application.second,b);
    auto value=dt::normalize(application.first,b);
    auto checked=checker.check_with_budget(value,type,b);
    if(!checked)throw ind::Error(checked.diagnostic.message,checked.diagnostic.status);
    auto eq=checker.check_with_budget(dt::refl(type,value),dt::id(type,application.first,value),b);
    if(!eq)throw ind::Error(eq.diagnostic.message,eq.diagnostic.status);
    return {dt::serialize(value,type,limits),dt::serialize(eq.checked->term(),eq.checked->type(),limits)};
}
inline NormalForm normal_form(const ind::CheckedTerm& t,const std::vector<Expr>& args={},Limits limits={}){
    Budget b(limits);ind::Checker checker(t.signature());
    auto application=normalize_detail::application(checker,t.term(),args,b);
    auto type=ind::normalize(t.signature(),application.second,b);
    auto value=ind::normalize(t.signature(),application.first,b);
    auto checked=checker.check_with_budget(value,type,b);
    if(!checked)throw ind::Error(checked.diagnostic.message,checked.diagnostic.status);
    auto eq=checker.check_with_budget(dt::refl(type,value),dt::id(type,application.first,value),b);
    if(!eq)throw ind::Error(eq.diagnostic.message,eq.diagnostic.status);
    return {ind::serialize(*checked.checked,limits),ind::serialize(*eq.checked,limits)};
}
inline bool verify_normal_form(const dt::CheckedTerm& t,const std::vector<Expr>& args,const NormalForm& r,Limits limits={}){
    try{
        Budget b(limits);auto a=normalize_detail::application(dt::Checker(),t.term(),args,b);
        auto local=limits;local.steps=(limits.steps-b.used())/3;
        auto value=dt::check_serialized(r.value,local);if(!value)return false;b.tick(local.steps);
        auto identity=dt::check_serialized(r.identity,local);if(!identity)return false;b.tick(local.steps);
        auto type=dt::normalize(a.second,b);
        const auto& v=value.checked->term();
        return value.checked->type()==type&&dt::normalize(v,b)==v&&identity.checked->type()==dt::id(type,a.first,v);
    }catch(const std::exception&){return false;}
}
inline bool verify_normal_form(const ind::CheckedTerm& t,const std::vector<Expr>& args,const NormalForm& r,Limits limits={}){
    try{
        Budget b(limits);auto a=normalize_detail::application(ind::Checker(t.signature()),t.term(),args,b);
        auto local=limits;local.steps=(limits.steps-b.used())/3;
        auto value=ind::check_serialized_for(t.signature(),r.value,local);if(!value)return false;b.tick(local.steps);
        auto identity=ind::check_serialized_for(t.signature(),r.identity,local);if(!identity)return false;b.tick(local.steps);
        auto type=ind::normalize(t.signature(),a.second,b);
        const auto& v=value.checked->term();
        return value.checked->type()==type&&ind::normalize(t.signature(),v,b)==v&&identity.checked->type()==dt::id(type,a.first,v);
    }catch(const std::exception&){return false;}
}
}
