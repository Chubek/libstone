#pragma once
#include "DependentType.hpp"
#include "Serialization.hpp"

namespace Firestone::proof::dtt {
class Checker;
class CheckedTerm {
    friend class Checker;
    Expr term_,type_;
    explicit CheckedTerm(Expr t,Expr type):term_(std::move(t)),type_(std::move(type)){}
public:
    CheckedTerm(const CheckedTerm&)=default;
    CheckedTerm& operator=(const CheckedTerm&)=default;
    const Expr& term()const noexcept{return term_;}
    const Expr& type()const noexcept{return type_;}
};
struct Result {std::optional<CheckedTerm> checked;Diagnostic diagnostic;explicit operator bool()const{return checked.has_value();}};
class Checker {
    using Env=std::vector<Expr>;
    static bool conversion(const Expr& a,const Expr& b,Budget& budget){return normalize(a,budget)==normalize(b,budget);}
    static void same(const Expr& a,const Expr& b,Budget& budget){require(conversion(a,b,budget),"dependent type mismatch");}
    static Level sort(const Expr& t,Env& env,Budget& budget,std::size_t depth){
        auto type=normalize(infer(t,env,budget,depth+1),budget);
        require(type.kind()==Kind::Universe,"dependent type must inhabit universe");return type.index();
    }
    static Expr under(const Expr& a,const Expr& body,Env& env,Budget& budget,std::size_t depth){
        env.push_back(a);auto out=infer(body,env,budget,depth+1);env.pop_back();return out;
    }
    static Expr infer(const Expr& t,Env& env,Budget& budget,std::size_t depth){
        budget.tick();budget.depth(depth);
        const auto& a=t.args();
        const auto sub=[&](const Expr& x){return infer(x,env,budget,depth+1);};
        const auto check=[&](const Expr& x,const Expr& type){same(sub(x),type,budget);};
        const auto at=[&](const Expr& x){return lift(x,1,0,budget);};
        switch(t.kind()){
        case Kind::Universe:return universe(successor(t.index()));
        case Kind::Var:
            require(t.index()<env.size(),"unbound dependent variable");
            return lift(env[env.size()-1-t.index()],static_cast<std::ptrdiff_t>(t.index()+1),0,budget);
        case Kind::Pi:case Kind::Sigma:{
            auto u=sort(a[0],env,budget,depth);env.push_back(a[0]);
            auto v=sort(a[1],env,budget,depth);env.pop_back();return universe(product_universe(u,v));
        }
        case Kind::Lambda:{
            sort(a[0],env,budget,depth);return pi(a[0],under(a[0],a[1],env,budget,depth));
        }
        case Kind::Apply:{
            auto f=normalize(sub(a[0]),budget);require(f.kind()==Kind::Pi,"dependent application requires Pi");
            check(a[1],f.args()[0]);return subst(f.args()[1],a[1],0,budget);
        }
        case Kind::Let:{
            sort(a[0],env,budget,depth);check(a[1],a[0]);auto type=under(a[0],a[2],env,budget,depth);
            return subst(type,a[1],0,budget);
        }
        case Kind::Pair:{
            sort(a[0],env,budget,depth);auto s=normalize(a[0],budget);require(s.kind()==Kind::Sigma,"pair annotation must be Sigma");
            check(a[1],s.args()[0]);check(a[2],subst(s.args()[1],a[1],0,budget));return a[0];
        }
        case Kind::First:case Kind::Second:{
            auto s=normalize(sub(a[0]),budget);require(s.kind()==Kind::Sigma,"projection requires Sigma");
            return t.kind()==Kind::First?s.args()[0]:subst(s.args()[1],Expr::make(Kind::First,{a[0]}),0,budget);
        }
        case Kind::Nat:return universe(0);
        case Kind::Zero:return nat();
        case Kind::Succ:check(a[0],nat());return nat();
        case Kind::NatRec:{
            // rec P z s n : P n, P : Pi Nat Type_u.
            auto motive=normalize(sub(a[0]),budget);
            require(motive.kind()==Kind::Pi,"NatRec motive must be Pi");
            same(motive.args()[0],nat(),budget);
            require(normalize(motive.args()[1],budget).kind()==Kind::Universe,"NatRec motive must return types");
            check(a[1],app(a[0],zero()));check(a[3],nat());
            auto ih=app(at(a[0]),var(0));
            auto result=app(lift(a[0],2,0,budget),succ(var(1)));
            check(a[2],pi(nat(),pi(ih,result)));
            return app(a[0],a[3]);
        }
        case Kind::Id:{
            auto u=sort(a[0],env,budget,depth);check(a[1],a[0]);check(a[2],a[0]);return universe(u);
        }
        case Kind::Refl:{
            sort(a[0],env,budget,depth);check(a[1],a[0]);return id(a[0],a[1],a[1]);
        }
        case Kind::Family:case Kind::Construct:case Kind::Eliminate:
            throw Error("inductive signature required");
        case Kind::J:{
            // Based J A x P base y p; P : Pi y:A. Pi p:Id A x y. Type_u.
            sort(a[0],env,budget,depth);check(a[1],a[0]);check(a[4],a[0]);check(a[5],id(a[0],a[1],a[4]));
            auto motive=normalize(sub(a[2]),budget);require(motive.kind()==Kind::Pi,"J motive requires Pi");
            same(motive.args()[0],a[0],budget);
            auto inner=normalize(motive.args()[1],budget);require(inner.kind()==Kind::Pi,"J equality motive requires Pi");
            same(inner.args()[0],id(at(a[0]),at(a[1]),var(0)),budget);
            require(normalize(inner.args()[1],budget).kind()==Kind::Universe,"J motive must return types");
            check(a[3],app(app(a[2],a[1]),refl(a[0],a[1])));
            return app(app(a[2],a[4]),a[5]);
        }
        }
        throw Error("unknown dependent inference");
    }
public:
    Result check_with_budget(const Expr& term,const Expr& expected,Budget& b)const{
        try{
            Env env;sort(expected,env,b,1);auto inferred=infer(term,env,b,1);same(inferred,expected,b);
            return {CheckedTerm(term,expected),{Status::Checked,"dependent type replay succeeded",{}}};
        }catch(const Error& e){return {{},{e.status(),e.what(),{}}};}
        catch(const std::bad_alloc&){return {{},{Status::ResourceLimit,"allocation failure",{}}};}
        catch(const std::exception& e){return {{},{Status::Error,e.what(),{}}};}
    }
    Result check(const Expr& term,const Expr& expected,Limits limits={})const{
        Budget b(limits);return check_with_budget(term,expected,b);
    }
    Expr infer_closed_with_budget(const Expr& term,Budget& b)const{
        Env env;return infer(term,env,b,1);
    }
    Expr infer_closed(const Expr& term,Limits limits={})const{
        Budget b(limits);return infer_closed_with_budget(term,b);
    }
};
// Separate wire identity: DTT evidence cannot be read as a HOL theorem.
inline Expr decode(std::string_view input,Budget& b,std::size_t depth=1){
    b.tick();b.depth(depth);bounded(input.size()<=structural_limit,"DTT wire structure limit");
    wire::Reader r(input,b);auto k=r.number(';'),i=r.number(';');
    require(k<=static_cast<unsigned>(Kind::J),"unknown DTT tag");
    std::vector<Expr> children;
    while(!r.done()){bounded(children.size()<6,"DTT wire arity");children.push_back(decode(r.take(),b,depth+1));}
    auto t=Expr::make(static_cast<Kind>(k),std::move(children),i);require(t.key()==input,"noncanonical DTT term");return t;
}
inline std::string serialize(const Expr& term,const Expr& type,Limits limits={}){
    std::string out="FSD1;";field(out,term.key());field(out,type.key());wire::check_size(out,limits);return out;
}
inline Result check_serialized_with_budget(std::string_view input,Budget& b){
    try{
        bounded(input.size()<=b.limits().bytes,"DTT artifact limit");require(input.substr(0,5)=="FSD1;","DTT artifact magic");
        wire::Reader r(input.substr(5),b);auto term=decode(r.take(),b),type=decode(r.take(),b);r.end();
        return Checker().check_with_budget(term,type,b);
    }catch(const Error& e){return {{},{e.status(),e.what(),{}}};}
    catch(const std::bad_alloc&){return {{},{Status::ResourceLimit,"allocation failure",{}}};}
    catch(const std::exception& e){return {{},{Status::Error,e.what(),{}}};}
}
inline Result check_serialized(std::string_view input,Limits limits={}){
    Budget b(limits);return check_serialized_with_budget(input,b);
}
}
