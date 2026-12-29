#pragma once
#include <libproof/LibProof.hpp>

namespace henpeck::algorithms::natural_deduction {
namespace fp = Firestone::proof;

// The producer holds no theorem-construction privilege. Each new root is
// transactionally replayed, and whole-theorem export replays again. IDs name
// checked inferences in this particular arena, not globally valid theorems.
class Arena {
    fp::Theory theory_;
    fp::Policy policy_;
    fp::Limits limits_;
    fp::Budget budget_;
    std::vector<fp::ProofNode> nodes_;
    std::map<fp::ProofId,fp::Judgment> judgments_;

    void check_cost(std::size_t n){budget_.tick(n);}
    void validate(const fp::Certificate& cert){
        auto local=limits_;
        local.steps=limits_.steps-budget_.used();
        auto result=fp::Kernel().check(theory_,cert,policy_,local);
        check_cost(std::max<std::size_t>(result.steps,1));
        if(!result)throw fp::Error(result.diagnostic.message,result.diagnostic.status);
    }
    fp::Certificate compact(fp::ProofId root,const fp::Judgment& j){
        // Account for whole-arena traversal even if only a few nodes are live.
        check_cost(nodes_.size()+1);
        return fp::compact_certificate(theory_,nodes_,root,j,limits_);
    }
public:
    explicit Arena(fp::Theory t,fp::Policy p={},fp::Limits l={})
      :theory_(std::move(t)),policy_(std::move(p)),limits_(l),budget_(l){}
    const fp::Theory& theory()const noexcept{return theory_;}
    const fp::Policy& policy()const noexcept{return policy_;}
    const fp::Judgment& judgment(fp::ProofId id)const{
        auto i=judgments_.find(id);fp::require(i!=judgments_.end(),"unknown checked natural deduction node");return i->second;
    }
    std::size_t node_count()const noexcept{return nodes_.size();}
    std::size_t checked_count()const noexcept{return judgments_.size();}
    std::size_t used_steps()const noexcept{return budget_.used();}
    // Generic exact inference for advanced consumers. Inference shape,
    // assumptions, theory identity, side conditions and axiom policy are
    // all reconstructed by the existing LibProof LCF checker.
    fp::ProofId derive(fp::ProofNode node,fp::Judgment claim){
        fp::bounded(nodes_.size()<limits_.nodes,"natural deduction node limit");
        check_cost(node.premises.size());
        for(auto p:node.premises)(void)judgment(p);
        auto root=nodes_.size();nodes_.push_back(std::move(node));
        try{
            auto cert=compact(root,claim);validate(cert);
            judgments_.emplace(root,std::move(claim));
            return root;
        }catch(...){nodes_.pop_back();throw;}
    }
    // Import a checked proof artifact, not a proof ID or a theorem flag.
    // The full claimed judgment must equal the caller's expected judgment.
    fp::ProofId import(const fp::Certificate& cert,const fp::Judgment& expected){
        fp::require(cert.claim==expected,"import judgment mismatch");
        fp::bounded(cert.nodes.size()<=limits_.nodes-nodes_.size(),"natural deduction import limit");
        validate(cert);
        const auto offset=nodes_.size();
        try{
            for(auto node:cert.nodes){for(auto& id:node.premises)id+=offset;nodes_.push_back(std::move(node));}
            auto root=offset+cert.root;
            judgments_.emplace(root,expected);return root;
        }catch(...){nodes_.erase(nodes_.begin()+static_cast<std::ptrdiff_t>(offset),nodes_.end());throw;}
    }
    fp::Certificate certificate(fp::ProofId id){
        auto result=compact(id,judgment(id));validate(result);return result;
    }
    fp::ProofId assume(fp::Term p){return derive({fp::Rule::Assume,{}, {p}},{{p},p});}
    fp::ProofId truth(){return derive({fp::Rule::Truth},{{},fp::Term::truth(true)});}
    fp::ProofId weaken(fp::ProofId id,const fp::Context& expected){
        const auto& j=judgment(id);
        fp::require(std::includes(expected.begin(),expected.end(),j.assumptions.begin(),j.assumptions.end()),"weakening cannot remove assumptions");
        if(j.assumptions==expected)return id;
        return derive({fp::Rule::Weaken,{id},std::vector<fp::Term>(expected.begin(),expected.end())},{expected,j.conclusion});
    }
    fp::ProofId false_elim(fp::ProofId id,fp::Term target){
        return derive({fp::Rule::FalseElim,{id},{target}},{judgment(id).assumptions,target});
    }
    fp::ProofId imp_intro(fp::ProofId id,const fp::Term& p){
        auto g=judgment(id);g.assumptions.erase(p);g.conclusion=fp::implies(p,g.conclusion);
        return derive({fp::Rule::ImpIntro,{id},{p}},std::move(g));
    }
    fp::ProofId imp_elim(fp::ProofId function,fp::ProofId arg){
        auto f=judgment(function);auto a=judgment(arg);
        fp::require(f.conclusion.op()==fp::Op::Imp,"implication expected");
        return derive({fp::Rule::ImpElim,{function,arg}},
            {fp::merge(std::move(f.assumptions),a.assumptions),f.conclusion.args()[1]});
    }
    // Replace a branch assumption by a checked proof of that proposition.
    fp::ProofId cut(fp::ProofId proof,fp::ProofId branch){
        const auto& lemma=judgment(proof);
        fp::require(judgment(branch).assumptions.count(lemma.conclusion),"cut formula missing from branch");
        fp::bounded(limits_.nodes-nodes_.size()>=2,"natural deduction cut node limit");
        const auto implication=imp_intro(branch,lemma.conclusion);
        try{
            return imp_elim(implication,proof);
        }catch(...){
            judgments_.erase(implication);
            nodes_.pop_back();
            throw;
        }
    }
    fp::ProofId and_intro(fp::ProofId l,fp::ProofId r){
        auto a=judgment(l),b=judgment(r);
        return derive({fp::Rule::AndIntro,{l,r}},
            {fp::merge(std::move(a.assumptions),b.assumptions),fp::conjunction(a.conclusion,b.conclusion)});
    }
    fp::ProofId and_elim(fp::ProofId id,bool left){
        auto j=judgment(id);fp::require(j.conclusion.op()==fp::Op::And,"conjunction expected");
        return derive({left?fp::Rule::AndLeft:fp::Rule::AndRight,{id}},
                      {std::move(j.assumptions),j.conclusion.args()[left?0:1]});
    }
    fp::ProofId or_intro(fp::ProofId id,const fp::Term& other,bool left){
        auto j=judgment(id);
        return derive({left?fp::Rule::OrLeft:fp::Rule::OrRight,{id},{other}},
            {std::move(j.assumptions),left?fp::disjunction(j.conclusion,other):fp::disjunction(other,j.conclusion)});
    }
    fp::ProofId or_elim(fp::ProofId disj,fp::ProofId left,fp::ProofId right){
        auto d=judgment(disj),l=judgment(left),r=judgment(right);
        fp::require(d.conclusion.op()==fp::Op::Or,"disjunction expected");
        l.assumptions.erase(d.conclusion.args()[0]);r.assumptions.erase(d.conclusion.args()[1]);
        return derive({fp::Rule::OrElim,{disj,left,right}},
            {fp::merge(std::move(d.assumptions),fp::merge(std::move(l.assumptions),r.assumptions)),l.conclusion});
    }
    fp::ProofId not_intro(fp::ProofId id,const fp::Term& p){
        auto j=judgment(id);j.assumptions.erase(p);
        return derive({fp::Rule::NotIntro,{id},{p}},{std::move(j.assumptions),fp::negate(p)});
    }
    fp::ProofId not_elim(fp::ProofId n,fp::ProofId p){
        auto a=judgment(n),b=judgment(p);
        return derive({fp::Rule::NotElim,{n,p}},{fp::merge(std::move(a.assumptions),b.assumptions),fp::Term::truth(false)});
    }
    fp::ProofId forall_intro(fp::ProofId id,const fp::Term& variable){
        auto j=judgment(id);
        auto claim=fp::abstract(fp::Op::Forall,variable,j.conclusion,budget_);
        return derive({fp::Rule::ForallIntro,{id},{variable}},{std::move(j.assumptions),claim});
    }
    fp::ProofId forall_elim(fp::ProofId id,const fp::Term& value){
        auto j=judgment(id);
        auto claim=fp::instantiate(j.conclusion,value,budget_);
        return derive({fp::Rule::ForallElim,{id},{value}},{std::move(j.assumptions),claim});
    }
    fp::ProofId exists_intro(fp::ProofId id,const fp::Term& exists,const fp::Term& value){
        return derive({fp::Rule::ExistsIntro,{id},{exists,value}},{judgment(id).assumptions,exists});
    }
    fp::ProofId exists_elim(fp::ProofId exists,fp::ProofId branch,const fp::Term& variable){
        auto e=judgment(exists),b=judgment(branch);
        b.assumptions.erase(fp::instantiate(e.conclusion,variable,budget_));
        return derive({fp::Rule::ExistsElim,{exists,branch},{variable}},
                      {fp::merge(std::move(b.assumptions),e.assumptions),b.conclusion});
    }
    fp::ProofId refl(const fp::Term& t){return derive({fp::Rule::Refl,{}, {t}},{{},fp::equal(t,t)});}
    fp::ProofId convert(const fp::Term& a,const fp::Term& b){
        return derive({fp::Rule::Convert,{}, {a,b}},{{},fp::equal(a,b)});
    }
    fp::ProofId eq_subst(fp::ProofId eq,fp::ProofId proof,const fp::Term& motive){
        auto e=judgment(eq),p=judgment(proof);
        fp::require(e.conclusion.op()==fp::Op::Equal,"equality expected");
        auto claim=fp::instantiate(motive,e.conclusion.args()[1],budget_);
        return derive({fp::Rule::EqSubst,{eq,proof},{motive}},
                      {fp::merge(std::move(e.assumptions),p.assumptions),std::move(claim)});
    }
    fp::ProofId excluded_middle(const fp::Term& p){
        return derive({fp::Rule::ExcludedMiddle,{}, {p}},{{},fp::disjunction(p,fp::negate(p))});
    }
    fp::ProofId definition(const std::string& n){
        const auto& defs=theory_.definitions();auto i=defs.find(n);
        fp::require(i!=defs.end(),"unknown definition");
        return derive({fp::Rule::Definition,{},{},n},{{},fp::equal(fp::Term::constant(n,i->second.type()),i->second)});
    }
    fp::ProofId axiom(const std::string& n){
        const auto& axioms=theory_.axioms();auto i=axioms.find(n);
        fp::require(i!=axioms.end(),"unknown axiom");
        return derive({fp::Rule::Axiom,{},{},n},{{},i->second});
    }
};
}
