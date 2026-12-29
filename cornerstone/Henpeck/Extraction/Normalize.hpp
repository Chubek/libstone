#pragma once
#include "Extract.hpp"
#include <variant>

namespace Henpeck::extraction {
struct NormalForm {
    std::string value;
    std::string identity;
};

enum class Projection { First, Second };
// An Expr is a closed argument to the current dependent function.
using Elimination = std::variant<Expr,Projection>;

namespace normalize_detail {
template<class Result>
auto checked(Result r){
    if(!r)throw ind::Error(r.diagnostic.message,r.diagnostic.status);
    return *r.checked;
}

// Use the original FSD1 wire reader, decoder and checker with the caller's
// budget, so a sequence of replays consumes real steps instead of fixed shares.
inline dt::CheckedTerm replay_base(std::string_view input,Budget& b){
    using Firestone::proof::wire::Reader;
    bounded(input.size()<=b.limits().bytes,"DTT artifact limit");
    require(input.substr(0,5)=="FSD1;","DTT artifact magic");
    Reader reader(input.substr(5),b);
    auto term=dt::decode(reader.take(),b);
    auto type=dt::decode(reader.take(),b);
    reader.end();
    return checked(dt::Checker().check_with_budget(term,type,b));
}

inline dt::CheckedTerm replay(const dt::CheckedTerm&,std::string_view input,Budget& b){
    return replay_base(input,b);
}
inline ind::CheckedTerm replay(const ind::CheckedTerm& t,std::string_view input,Budget& b){
    return checked(ind::check_serialized_for_with_budget(t.signature(),input,b));
}
inline std::string serialize(const dt::CheckedTerm& t,const Limits& limits){
    return dt::serialize(t.term(),t.type(),limits);
}
inline std::string serialize(const ind::CheckedTerm& t,const Limits& limits){
    return ind::serialize(t,limits);
}
inline Expr reduce(const dt::CheckedTerm&,const Expr& e,Budget& b){return dt::normalize(e,b);}
inline Expr reduce(const ind::CheckedTerm& t,const Expr& e,Budget& b){
    return ind::normalize(t.signature(),e,b);
}

template<class Term,class Checker>
std::pair<Expr,Expr> specialize(const Term& source,const Checker& checker,
                                const std::vector<Elimination>& spine,Budget& b){
    bounded(spine.size()<=b.limits().nodes,"normalization elimination limit");
    auto term=source.term(),type=source.type();
    b.depth(term.depth());
    for(const auto& step:spine){
        b.tick();
        const auto shape=reduce(source,type,b);
        if(const auto* arg=std::get_if<Expr>(&step)){
            require(shape.kind()==Kind::Pi,"dependent application requires Pi");
            checked(checker.check_with_budget(*arg,shape.args()[0],b));
            type=dt::subst(shape.args()[1],*arg,0,b);
            term=dt::app(term,*arg);
        }else{
            require(shape.kind()==Kind::Sigma,"projection requires Sigma");
            auto first=Expr::make(Kind::First,{term});
            switch(std::get<Projection>(step)){
            case Projection::First:
                type=shape.args()[0];
                term=first;
                break;
            case Projection::Second:
                type=dt::subst(shape.args()[1],first,0,b);
                term=Expr::make(Kind::Second,{term});
                break;
            default:throw ind::Error("unknown normalization projection");
            }
        }
        b.depth(term.depth());
    }
    return {term,reduce(source,type,b)};
}

template<class Term,class Checker>
NormalForm produce(const Term& source,const Checker& checker,
                   const std::vector<Elimination>& spine,Limits limits){
    Budget b(limits);
    auto [original,type]=specialize(source,checker,spine,b);
    auto value=reduce(source,original,b);
    auto normal=checked(checker.check_with_budget(value,type,b));
    auto identity=checked(checker.check_with_budget(dt::refl(type,value),dt::id(type,original,value),b));
    return {normalize_detail::serialize(normal,limits),normalize_detail::serialize(identity,limits)};
}

template<class Term,class Checker>
bool verify(const Term& source,const Checker& checker,const std::vector<Elimination>& spine,
            const NormalForm& r,Limits limits){
    Budget b(limits);
    auto [original,type]=specialize(source,checker,spine,b);
    auto value=replay(source,r.value,b);
    if(value.type()!=type)return false;
    auto identity=replay(source,r.identity,b);
    const auto& v=value.term();
    return identity.type()==dt::id(type,original,v)&&reduce(source,v,b)==v;
}

inline std::vector<Elimination> applications(const std::vector<Expr>& args,Limits limits){
    bounded(args.size()<=limits.nodes,"application argument limit");
    return std::vector<Elimination>(args.begin(),args.end());
}
}

inline NormalForm normal_form_spine(const dt::CheckedTerm& t,const std::vector<Elimination>& spine,Limits limits={}){
    return normalize_detail::produce(t,dt::Checker(),spine,limits);
}
inline NormalForm normal_form_spine(const ind::CheckedTerm& t,const std::vector<Elimination>& spine,Limits limits={}){
    return normalize_detail::produce(t,ind::Checker(t.signature()),spine,limits);
}
inline bool verify_normal_form_spine(const dt::CheckedTerm& t,const std::vector<Elimination>& spine,
                                     const NormalForm& r,Limits limits={}){
    try{return normalize_detail::verify(t,dt::Checker(),spine,r,limits);}
    catch(const std::exception&){return false;}
}
inline bool verify_normal_form_spine(const ind::CheckedTerm& t,const std::vector<Elimination>& spine,
                                     const NormalForm& r,Limits limits={}){
    try{return normalize_detail::verify(t,ind::Checker(t.signature()),spine,r,limits);}
    catch(const std::exception&){return false;}
}

inline NormalForm normal_form(const dt::CheckedTerm& t,const std::vector<Expr>& args={},Limits limits={}){
    return normal_form_spine(t,normalize_detail::applications(args,limits),limits);
}
inline NormalForm normal_form(const ind::CheckedTerm& t,const std::vector<Expr>& args={},Limits limits={}){
    return normal_form_spine(t,normalize_detail::applications(args,limits),limits);
}
inline bool verify_normal_form(const dt::CheckedTerm& t,const std::vector<Expr>& args,const NormalForm& r,Limits limits={}){
    try{return verify_normal_form_spine(t,normalize_detail::applications(args,limits),r,limits);}
    catch(const std::exception&){return false;}
}
inline bool verify_normal_form(const ind::CheckedTerm& t,const std::vector<Expr>& args,const NormalForm& r,Limits limits={}){
    try{return verify_normal_form_spine(t,normalize_detail::applications(args,limits),r,limits);}
    catch(const std::exception&){return false;}
}
}
