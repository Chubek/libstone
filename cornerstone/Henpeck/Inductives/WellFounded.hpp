#pragma once
#include "Inductive.hpp"

namespace Henpeck::inductive {
// Well-founded recursion by *accessibility*, not an untrusted termination
// oracle. A relation is any closed FSD1 Nat -> Nat -> Type0 expression. Its
// orientation is R(predecessor,current). A caller must supply an actual
// accessibility witness (or a proof for every state for the closed variant).
// Natural numbers can encode arbitrary finite representations of states.
class WellFounded {
    Expr relation_;
    Signature signature_;
    static Signature make_signature(const Expr& r,Limits limits){
        Budget b(limits);
        auto checked=dt::Checker().check_with_budget(r,pi(nat(),pi(nat(),universe(0))),b);
        if(!checked)throw Error(checked.diagnostic.message,checked.diagnostic.status);
        // Acc(n) <- n, (m:Nat) -> R(m,n) -> Acc(m).
        auto domain=app(app(r,var(0)),var(1));
        auto children=pi(nat(),pi(domain,family(0,{var(1)})));
        return Signature::admit({{"WFAcc",1}},{{"WFIntro",0,{Field::data(nat()),Field::positive(children)},{var(1)}}},b);
    }
    static CheckedTerm checked(const Signature& s,const Expr& term,const Expr& type,Budget& b){
        auto result=Checker(s).check_with_budget(term,type,b);
        if(!result)throw Error(result.diagnostic.message,result.diagnostic.status);
        return *result.checked;
    }
    Expr motive_type(const Expr& p,Budget& b)const{
        auto ty=normalize(signature_,Checker(signature_).infer_closed_with_budget(p,b),b);
        require(ty.kind()==Kind::Pi&&ty.args()[0]==nat()&&ty.args()[1].kind()==Kind::Universe,
            "well-founded motive must be a closed Nat -> Type expression");
        return ty;
    }
    CheckedTerm recursor_impl(const Expr& p,const Expr& step,Budget& b)const{
        (void)motive_type(p,b);
        auto r=app(app(relation_,var(0)),var(1));
        auto ih=pi(nat(),pi(r,app(p,var(1))));
        // The step receives only the current state and a predecessor function.
        // That function's dependent type requires evidence of R for each call.
        auto step_type=pi(nat(),pi(ih,app(p,var(1))));
        (void)checked(signature_,step,step_type,b);
        auto motive=dt::lam(nat(),dt::lam(family(0,{var(0)}),app(p,var(1))));
        auto telescope=detail::branch_type(signature_,0,{motive},b);
        std::vector<Expr> domains;auto tail=telescope;
        for(unsigned i=0;i<3;++i){require(tail.kind()==Kind::Pi,"accessibility branch telescope");domains.push_back(tail.args()[0]);tail=tail.args()[1];}
        auto method=app(app(step,var(2)),var(0));
        for(auto i=domains.rbegin();i!=domains.rend();++i)method=dt::lam(*i,method);
        auto acc=family(0,{var(0)});
        auto body=eliminate(0,{motive},{method},var(0));
        auto term=dt::lam(nat(),dt::lam(acc,body));
        return checked(signature_,term,pi(nat(),pi(acc,app(p,var(1)))),b);
    }
public:
    explicit WellFounded(Expr relation,Limits limits={}):relation_(std::move(relation)),signature_(make_signature(relation_,limits)){}
    const Signature& signature()const noexcept{return signature_;}
    const Expr& relation()const noexcept{return relation_;}
    Expr accessible(Expr state)const{return family(0,{std::move(state)});}
    Expr intro(Expr state,Expr children)const{return construct(0,{std::move(state),std::move(children)});}
    CheckedTerm recursor(const Expr& motive,const Expr& step,Limits limits={})const{
        Budget b(limits);return recursor_impl(motive,step,b);
    }
    CheckedTerm define(const Expr& motive,const Expr& step,const Expr& well_founded,Limits limits={})const{
        Budget b(limits);
        (void)checked(signature_,well_founded,pi(nat(),accessible(var(0))),b);
        auto rec=recursor_impl(motive,step,b);
        auto term=dt::lam(nat(),app(app(rec.term(),var(0)),app(well_founded,var(0))));
        return checked(signature_,term,pi(nat(),app(motive,var(0))),b);
    }
};
}
