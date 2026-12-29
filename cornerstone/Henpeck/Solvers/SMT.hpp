#pragma once
#include "DPLL.hpp"
namespace henpeck::solvers {
namespace fp=Firestone::proof;
struct SMTLimits {std::size_t atoms=12, subset=3, lemmas=64;};
// Bounded arithmetic lemma learning over a propositional abstraction.
// This is an eager finite DPLL(T)-style composition, not complete QF_LIA:
// only positive affine facts can enter LibProof's linear rule. Every theory
// lemma has its own proof and is discharged in the final SAT proof.
class AffineSMT {
    fp::Theory theory_;fp::Budget budget_;SMTLimits caps_;
    std::set<fp::Term> atoms_;
    std::map<fp::Term,fp::ProofId> learned_;
    std::vector<fp::ProofNode> nodes_;
    fp::ProofId add(fp::ProofNode n){budget_.tick();fp::bounded(nodes_.size()<budget_.limits().nodes,"SMT proof node limit");nodes_.push_back(std::move(n));return nodes_.size()-1;}
    void collect(const fp::Term& t){
        budget_.tick();if(fp::is_binder(t.op()))return;
        if((t.op()==fp::Op::Equal||t.op()==fp::Op::Le||t.op()==fp::Op::Lt)&&t.args()[0].type()==fp::Type::integer()) {
            try{(void)fp::affine(t.args()[0],budget_);(void)fp::affine(t.args()[1],budget_);atoms_.insert(t);}
            catch(const fp::Error& e){if(e.status()==fp::Status::ResourceLimit)throw;}
            fp::bounded(atoms_.size()<=caps_.atoms,"SMT arithmetic atom limit");return;
        }
        if(t.op()==fp::Op::And||t.op()==fp::Op::Or||t.op()==fp::Op::Imp||t.op()==fp::Op::Not||(t.op()==fp::Op::Equal&&t.args()[0].type()==fp::Type::boolean()))
            for(const auto& a:t.args())collect(a);
    }
    void lemma(const fp::Judgment& j){
        budget_.tick();if(learned_.size()>=caps_.lemmas)return;
        auto weights=fp::find_linear_weights(j,budget_);if(!weights)return;
        auto form=j.conclusion;for(const auto& a:j.assumptions)form=fp::implies(a,form);
        if(learned_.count(form))return;
        auto id=add({fp::Rule::Linear,{},fp::certificate_terms(j),{},{},std::move(*weights)});
        for(const auto& a:j.assumptions)id=add({fp::Rule::ImpIntro,{id},{a}});
        learned_.emplace(std::move(form),id);
    }
    void subsets(const std::vector<fp::Term>& atoms,fp::Context& selected,std::size_t next){
        budget_.tick();if(learned_.size()>=caps_.lemmas)return;
        if(!selected.empty())lemma({selected,fp::Term::truth(false)});
        for(const auto& a:atoms)if(!selected.count(a)&&a.op()!=fp::Op::Equal)lemma({selected,a});
        if(selected.size()>=caps_.subset)return;
        for(std::size_t i=next;i<atoms.size()&&learned_.size()<caps_.lemmas;++i){selected.insert(atoms[i]);subsets(atoms,selected,i+1);selected.erase(atoms[i]);}
    }
public:
    AffineSMT(fp::Theory t,fp::Limits l,SMTLimits caps):theory_(std::move(t)),budget_(l),caps_(caps){}
    std::optional<fp::Certificate> prove(const fp::Judgment& j,const fp::Policy& p){
        budget_=fp::Budget(budget_.limits());atoms_.clear();learned_.clear();nodes_.clear();
        if(!p.allow_classical||theory_.logic()!=fp::Logic::ClassicalHOL)return {};
        fp::bounded(caps_.subset<=fp::structural_depth,"SMT subset depth limit");
        theory_.validate(j,budget_);collect(j.conclusion);for(const auto& a:j.assumptions)collect(a);
        if(atoms_.empty())return {};
        fp::Context selected;subsets(std::vector<fp::Term>(atoms_.begin(),atoms_.end()),selected,0);
        if(learned_.empty())return {};
        // Treat each arithmetic lemma as a propositional assumption, then
        // replace it by the independently checkable proof above.
        auto expanded=j;
        for(const auto& item:learned_)expanded.assumptions.insert(item.first);
        auto encoding=fp::encode_refutation(expanded,budget_);auto left=budget_.limits();left.steps-=budget_.used();
        auto proof=DPLL(std::move(encoding.clauses),encoding.variables.size(),left).prove();if(!proof)return {};
        auto id=add({fp::Rule::RUP,{},fp::certificate_terms(expanded),{},std::move(*proof)});
        for(const auto& item:learned_)id=add({fp::Rule::ImpIntro,{id},{item.first}});
        for(auto i=learned_.rbegin();i!=learned_.rend();++i)id=add({fp::Rule::ImpElim,{id,i->second}});
        auto root=add({fp::Rule::Weaken,{id},std::vector<fp::Term>(j.assumptions.begin(),j.assumptions.end())});
        auto c=fp::compact_certificate(theory_,nodes_,root,j,budget_.limits());
        if(!fp::Kernel().check(theory_,c,p,budget_.limits()))return {};
        return c;
    }
};
inline fp::Tactic affine_smt(SMTLimits caps={}){
    return [caps](const fp::Theory& t,const fp::Judgment& j,const fp::Policy& p,fp::Limits l){return AffineSMT(t,l,caps).prove(j,p);};
}
}
