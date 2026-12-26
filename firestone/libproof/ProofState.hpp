#pragma once
#include "Tactic.hpp"
namespace Firestone::proof {
using GoalId=std::size_t;
class ProofState {
    struct Goal { Judgment judgment; std::optional<ProofNode> refinement; std::optional<Certificate> solution; };
    Theory theory_;
    Policy policy_;
    Limits limits_;
    std::vector<Goal> goals_;
    GoalId append(Judgment j){
        bounded(goals_.size()<limits_.nodes,"proof state goal limit");
        goals_.push_back({std::move(j),{}, {}});return goals_.size()-1;
    }
    const Goal& open(GoalId id)const{
        require(id<goals_.size(),"unknown goal");require(!goals_[id].solution&&!goals_[id].refinement,"goal already refined");return goals_[id];
    }
    void room(std::size_t n)const{bounded(n<=limits_.nodes-goals_.size(),"proof state goal limit");}
public:
    ProofState(Theory theory,Judgment root,Policy policy={},Limits limits={})
        :theory_(std::move(theory)),policy_(std::move(policy)),limits_(limits){
        Budget b(limits_);theory_.validate(root,b);append(std::move(root));
    }
    std::vector<GoalId> pending()const{
        std::vector<GoalId> out;for(GoalId i=0;i<goals_.size();++i)if(!goals_[i].refinement&&!goals_[i].solution)out.push_back(i);return out;
    }
    const Judgment& judgment(GoalId id)const{return goals_.at(id).judgment;}
    GoalId intro(GoalId id){
        auto j=open(id).judgment;require(j.conclusion.op()==Op::Imp||j.conclusion.op()==Op::Not,"intro requires implication/negation");
        auto p=j.conclusion.args()[0];auto rule=j.conclusion.op()==Op::Imp?Rule::ImpIntro:Rule::NotIntro;
        j.assumptions.insert(p);j.conclusion=rule==Rule::ImpIntro?j.conclusion.args()[1]:Term::truth(false);
        room(1);
        auto child=append(std::move(j));goals_[id].refinement=ProofNode(rule,{child},{p});return child;
    }
    GoalId intro_forall(GoalId id){
        auto j=open(id).judgment;require(j.conclusion.op()==Op::Forall,"intro requires universal");
        Budget b(limits_);auto v=fresh_variable(j,j.conclusion.binder_type(),b);
        j.conclusion=instantiate(j.conclusion,v,b);room(1);
        auto child=append(std::move(j));goals_[id].refinement=ProofNode(Rule::ForallIntro,{child},{v});return child;
    }
    std::pair<GoalId,GoalId> split(GoalId id){
        auto j=open(id).judgment;require(j.conclusion.op()==Op::And,"split requires conjunction");
        room(2);auto a=append({j.assumptions,j.conclusion.args()[0]}),b=append({j.assumptions,j.conclusion.args()[1]});
        goals_[id].refinement=ProofNode(Rule::AndIntro,{a,b});return {a,b};
    }
    GoalId choose(GoalId id,bool left){
        auto j=open(id).judgment;require(j.conclusion.op()==Op::Or,"choose requires disjunction");
        room(1);auto a=append({j.assumptions,j.conclusion.args()[left?0:1]});
        goals_[id].refinement=ProofNode(left?Rule::OrLeft:Rule::OrRight,{a},{j.conclusion.args()[left?1:0]});return a;
    }
    GoalId witness(GoalId id,const Term& value){
        auto j=open(id).judgment;require(j.conclusion.op()==Op::Exists,"witness requires existential");
        Budget b(limits_);theory_.validate(value,b);
        auto instance=instantiate(j.conclusion,value,b);room(1);
        auto a=append({j.assumptions,std::move(instance)});
        goals_[id].refinement=ProofNode(Rule::ExistsIntro,{a},{j.conclusion,value});return a;
    }
    bool exact(GoalId id,Certificate cert){
        const auto& goal=open(id).judgment;
        if(cert.claim!=goal||!Kernel().check(theory_,cert,policy_,limits_))return false;
        goals_[id].solution=std::move(cert);return true;
    }
    bool apply(GoalId id,const Tactic& tactic){
        auto cert=run_tactic(tactic,theory_,open(id).judgment,policy_,limits_);return cert&&exact(id,std::move(*cert));
    }
    std::optional<Certificate> finish()const{
        if(!pending().empty())return {};
        Budget b(limits_);std::vector<ProofNode> nodes;
        // Descending goal IDs ensure children are emitted before parents.
        std::vector<ProofId> ids(goals_.size());
        for(std::size_t i=goals_.size();i>0;--i){
            const auto& g=goals_[i-1];b.tick();
            if(g.solution){
                const auto& c=*g.solution;auto offset=nodes.size();
                bounded(c.nodes.size()<=limits_.nodes-offset,"combined proof node limit");
                for(auto n:c.nodes){for(auto& p:n.premises)p+=offset;nodes.push_back(std::move(n));}
                ids[i-1]=offset+c.root;
            }else{
                auto n=*g.refinement;for(auto& p:n.premises)p=ids[p];
                bounded(nodes.size()<limits_.nodes,"combined proof node limit");nodes.push_back(std::move(n));
                ids[i-1]=nodes.size()-1;
                // Introduction discharges a term even if already present in the
                // parent context; explicit weakening restores exact goal context.
                bounded(nodes.size()<limits_.nodes,"combined proof node limit");
                nodes.emplace_back(Rule::Weaken,std::vector<ProofId>{ids[i-1]},std::vector<Term>(g.judgment.assumptions.begin(),g.judgment.assumptions.end()));
                ids[i-1]=nodes.size()-1;
            }
        }
        auto cert=certificate(theory_,std::move(nodes),ids[0],goals_[0].judgment,limits_);
        return Kernel().check(theory_,cert,policy_,limits_)?std::optional<Certificate>(std::move(cert)):std::nullopt;
    }
};
}
