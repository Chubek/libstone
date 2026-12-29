#pragma once
#include "DPLL.hpp"
namespace henpeck::solvers {
namespace fp=Firestone::proof;
struct GroundLimits {
    std::size_t term_rounds=1; // closure under named non-Boolean functions
    std::size_t terms=128;
    std::size_t instances=1024;
};
// Bounded first-order ground refutation. Only universal prefixes are
// instantiated; no unchecked Skolemization, general higher-order matching,
// or unification assumptions. Propositional resolution on these instances is
// sound, and its proof is composed with the actual ForallElim proofs.
class GroundResolution {
    fp::Theory theory_;
    fp::Budget budget_;
    GroundLimits caps_;
    std::set<fp::Term> pool_;
    std::map<fp::Term,fp::ProofId> facts_;
    std::vector<fp::ProofNode> nodes_;
    std::size_t instances_=0;
    fp::ProofId add(fp::ProofNode n){budget_.tick();fp::bounded(nodes_.size()<budget_.limits().nodes,"ground proof node limit");nodes_.push_back(std::move(n));return nodes_.size()-1;}
    void term(fp::Term t){
        budget_.tick();if(t.type().kind()==fp::Sort::Arrow||t.op()==fp::Op::Bound||pool_.count(t))return;
        fp::bounded(pool_.size()<std::min(caps_.terms,budget_.limits().nodes),"ground term pool limit");pool_.insert(std::move(t));
    }
    void collect(const fp::Term& t){
        budget_.tick();if(fp::is_binder(t.op())){
            collect(t.args()[0]);return;
        }
        // Syntactic subterms can be under binders; only collect well-scoped
        // standalone terms. A variable bound in the input is never guessed.
        if(t.type().kind()!=fp::Sort::Bool&&t.type().kind()!=fp::Sort::Arrow){
            try{theory_.validate(t,budget_);term(t);}catch(const fp::Error& e){if(e.status()==fp::Status::ResourceLimit)throw;}
        }
        for(const auto& a:t.args())collect(a);
    }
    void apply_args(const fp::Term& f,const fp::Context& snapshot,std::size_t depth){
        budget_.tick();budget_.depth(depth);
        if(f.type().kind()!=fp::Sort::Arrow){if(f.type().kind()!=fp::Sort::Bool)term(f);return;}
        const auto& arg=f.type().children()[0];
        if(arg.kind()==fp::Sort::Arrow)return;
        for(const auto& t:snapshot)if(t.type()==arg)apply_args(fp::apply(f,t),snapshot,depth+1);
    }
    void instantiate(const fp::Term& prop,fp::ProofId proof,std::size_t depth){
        budget_.tick();budget_.depth(depth);
        if(prop.op()!=fp::Op::Forall){facts_.emplace(prop,proof);return;}
        for(const auto& w:pool_)if(w.type()==prop.binder_type()){
            budget_.tick();fp::bounded(instances_<caps_.instances,"ground instance limit");++instances_;
            auto body=fp::instantiate(prop,w,budget_);instantiate(body,add({fp::Rule::ForallElim,{proof},{w}}),depth+1);
        }
    }
    void binder_sorts(const fp::Term& t,std::set<fp::Type>& types){
        budget_.tick();if(fp::is_binder(t.op()))types.insert(t.binder_type());for(const auto& a:t.args())binder_sorts(a,types);
    }
public:
    GroundResolution(fp::Theory t,fp::Limits limits,GroundLimits caps):theory_(std::move(t)),budget_(limits),caps_(caps){}
    std::optional<fp::Certificate> prove(const fp::Judgment& j,const fp::Policy& p){
        budget_=fp::Budget(budget_.limits());pool_.clear();facts_.clear();nodes_.clear();instances_=0;
        if(theory_.logic()!=fp::Logic::ClassicalHOL||!p.allow_classical||!fp::first_order(j,budget_.limits()))return {};
        theory_.validate(j,budget_);
        bool quantified=j.conclusion.op()==fp::Op::Forall;for(const auto& a:j.assumptions)quantified|=a.op()==fp::Op::Forall;
        if(!quantified)return {};
        fp::Context avoid=j.assumptions;avoid.insert(j.conclusion);std::vector<fp::Term> eigenvars;
        auto target=j.conclusion;
        while(target.op()==fp::Op::Forall){
            auto v=fp::fresh_variable({avoid,target},target.binder_type(),budget_);avoid.insert(fp::equal(v,v));eigenvars.push_back(v);term(v);
            target=fp::instantiate(target,v,budget_);
        }
        collect(target);std::set<fp::Type> sorts;for(const auto& a:j.assumptions){collect(a);binder_sorts(a,sorts);}
        term(fp::Term::truth(false));term(fp::Term::truth(true));
        for(const auto& c:theory_.constants())if(c.second.kind()!=fp::Sort::Arrow)term(fp::Term::constant(c.first,c.second));
        // Nonempty base sorts permit an arbitrary free element of that sort.
        // No witness is allowed to escape a quantifier introduction.
        for(const auto& type:sorts){
            bool exists=false;for(const auto& t:pool_)if(t.type()==type){exists=true;break;}
            if(!exists&&type.kind()!=fp::Sort::Arrow){auto v=fp::fresh_variable({avoid,target},type,budget_);avoid.insert(fp::equal(v,v));term(v);}
        }
        for(std::size_t round=0;round<caps_.term_rounds;++round){
            budget_.tick();fp::Context snapshot(pool_.begin(),pool_.end());
            for(const auto& c:theory_.constants())if(c.second.kind()==fp::Sort::Arrow)apply_args(fp::Term::constant(c.first,c.second),snapshot,1);
            if(snapshot.size()==pool_.size())break;
        }
        for(const auto& a:j.assumptions)instantiate(a,add({fp::Rule::Assume,{}, {a}}),1);
        fp::Judgment ground{{},target};for(const auto& item:facts_)ground.assumptions.insert(item.first);
        auto e=fp::encode_refutation(ground,budget_);auto remaining=budget_.limits();remaining.steps-=budget_.used();
        auto proof=DPLL(std::move(e.clauses),e.variables.size(),remaining).prove();if(!proof)return {};
        auto id=add({fp::Rule::RUP,{},fp::certificate_terms(ground),{},std::move(*proof)});
        // Discharge the ground premises, then apply their actual proofs;
        // no instantiated premise appears as an unproved assumption.
        for(const auto& a:ground.assumptions)id=add({fp::Rule::ImpIntro,{id},{a}});
        for(auto i=ground.assumptions.rbegin();i!=ground.assumptions.rend();++i)id=add({fp::Rule::ImpElim,{id,facts_.at(*i)}});
        for(auto i=eigenvars.rbegin();i!=eigenvars.rend();++i)id=add({fp::Rule::ForallIntro,{id},{*i}});
        auto root=add({fp::Rule::Weaken,{id},std::vector<fp::Term>(j.assumptions.begin(),j.assumptions.end())});
        auto cert=fp::compact_certificate(theory_,nodes_,root,j,budget_.limits());
        if(!fp::Kernel().check(theory_,cert,p,budget_.limits()))return {};
        return cert;
    }
};
inline fp::Tactic ground_resolution(GroundLimits caps={}){
    return [caps](const fp::Theory& t,const fp::Judgment& j,const fp::Policy& p,fp::Limits l){return GroundResolution(t,l,caps).prove(j,p);};
}
}
