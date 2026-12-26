#pragma once
#include "Kernel.hpp"
namespace Firestone::proof {
inline Certificate compact_certificate(const Theory& theory,const std::vector<ProofNode>& nodes,ProofId root,Judgment claim,Limits limits={}){
    require(root<nodes.size(),"invalid proof root");
    std::vector<bool> live(nodes.size());live[root]=true;
    for(std::size_t i=nodes.size();i>0;--i)if(live[i-1])
        for(auto p:nodes[i-1].premises){require(p<i-1,"invalid proof edge");live[p]=true;}
    std::vector<ProofId> ids(nodes.size());std::vector<ProofNode> result;
    for(std::size_t i=0;i<nodes.size();++i)if(live[i]){
        ids[i]=result.size();auto n=nodes[i];for(auto& p:n.premises)p=ids[p];result.push_back(std::move(n));
    }
    return certificate(theory,std::move(result),ids[root],std::move(claim),limits);
}
inline std::vector<Term> certificate_terms(const Judgment& j){
    std::vector<Term> out{j.conclusion};out.insert(out.end(),j.assumptions.begin(),j.assumptions.end());return out;
}
inline Term fresh_variable(const Judgment& j,const Type& type,Budget& budget){
    std::set<Term> vars;collect_free(j.conclusion,vars,budget);for(const auto& a:j.assumptions)collect_free(a,vars,budget);
    for(std::size_t i=0;;++i){budget.tick();auto variable=Term::free("$e"+std::to_string(i),type);if(!vars.count(variable))return variable;}
}
// Bounded backward natural-deduction search plus forward implication and
// conjunction closure. No theorem authority in the search layer.
class ProofSearch {
    Theory theory_;
    Budget budget_;
    std::vector<ProofNode> nodes_;
    std::set<std::pair<Context,Term>> active_;
    ProofId add(ProofNode node){
        budget_.tick();bounded(nodes_.size()<budget_.limits().nodes,"proof search node limit");
        nodes_.push_back(std::move(node));return nodes_.size()-1;
    }
    bool projection_path(const Term& source,const Term& target,std::vector<std::size_t>& path,std::size_t depth){
        budget_.tick();if(depth>budget_.limits().depth)return {};
        if(source==target)return true;
        if(source.op()!=Op::And)return false;
        for(std::size_t i=0;i<2;++i){
            path.push_back(i);
            if(projection_path(source.args()[i],target,path,depth+1))return true;
            path.pop_back();
        }
        return false;
    }
    std::optional<ProofId> solve(const Judgment& goal,std::size_t depth){
        budget_.tick();if(depth>budget_.limits().depth)return {};
        auto key=std::make_pair(goal.assumptions,goal.conclusion);
        if(!active_.insert(key).second)return {};
        struct Erase {std::set<std::pair<Context,Term>>& s;std::pair<Context,Term> k;~Erase(){s.erase(k);}} guard{active_,key};
        const auto& p=goal.conclusion;
        if(goal.assumptions.count(p))return add({Rule::Assume,{}, {p}});
        if(p.op()==Op::True)return add({Rule::Truth});
        if(goal.assumptions.count(Term::truth(false)))return add({Rule::FalseElim,{add({Rule::Assume,{}, {Term::truth(false)}})}, {p}});
        if(p.op()==Op::Equal&&definitionally_equal(theory_,p.args()[0],p.args()[1],budget_))return add({Rule::Convert,{},p.args()});
        if(p.op()==Op::Imp||p.op()==Op::Not){
            auto gamma=goal.assumptions;gamma.insert(p.args()[0]);
            auto child=solve({std::move(gamma),p.op()==Op::Imp?p.args()[1]:Term::truth(false)},depth+1);
            if(child)return add({p.op()==Op::Imp?Rule::ImpIntro:Rule::NotIntro,{*child},{p.args()[0]}});
        }
        if(p.op()==Op::And){
            auto l=solve({goal.assumptions,p.args()[0]},depth+1);
            if(l){auto r=solve({goal.assumptions,p.args()[1]},depth+1);if(r)return add({Rule::AndIntro,{*l,*r}});}
        }
        if(p.op()==Op::Or){
            auto l=solve({goal.assumptions,p.args()[0]},depth+1);if(l)return add({Rule::OrLeft,{*l},{p.args()[1]}});
            auto r=solve({goal.assumptions,p.args()[1]},depth+1);if(r)return add({Rule::OrRight,{*r},{p.args()[0]}});
        }
        if(p.op()==Op::Forall){
            auto v=fresh_variable(goal,p.binder_type(),budget_);
            if(auto q=solve({goal.assumptions,instantiate(p,v,budget_)},depth+1))return add({Rule::ForallIntro,{*q},{v}});
        }
        for(const auto& a:goal.assumptions){
            if(a.op()==Op::And){
                std::vector<std::size_t> path;
                if(projection_path(a,p,path,depth)){
                    auto proof=add({Rule::Assume,{}, {a}});
                    for(auto i:path)proof=add({i==0?Rule::AndLeft:Rule::AndRight,{proof}});
                    return proof;
                }
            }
            if(a.op()==Op::Imp&&a.args()[1]==p){
                if(auto q=solve({goal.assumptions,a.args()[0]},depth+1))return add({Rule::ImpElim,{add({Rule::Assume,{}, {a}}),*q}});
            }
            if(a.op()==Op::Not&&goal.assumptions.count(a.args()[0])){
                auto np=add({Rule::Assume,{}, {a}}),pp=add({Rule::Assume,{}, {a.args()[0]}});
                return add({Rule::FalseElim,{add({Rule::NotElim,{np,pp}})}, {p}});
            }
            if(a.op()==Op::Or){
                auto l=goal.assumptions,r=goal.assumptions;l.erase(a);r.erase(a);l.insert(a.args()[0]);r.insert(a.args()[1]);
                if(auto x=solve({std::move(l),p},depth+1))
                    if(auto y=solve({std::move(r),p},depth+1))return add({Rule::OrElim,{add({Rule::Assume,{}, {a}}),*x,*y}});
            }
        }
        return {};
    }
public:
    explicit ProofSearch(const Theory& theory,Limits limits={}):theory_(theory),budget_(limits){}
    std::optional<Certificate> prove(const Judgment& goal,const Policy& policy={}){
        budget_=Budget(budget_.limits());nodes_.clear();active_.clear();theory_.validate(goal,budget_);
        auto root=solve(goal,1);
        if(!root && policy.allow_classical&&theory_.logic()==Logic::ClassicalHOL){
            auto proof=generate_rup(goal,budget_);
            if(proof)root=add({Rule::RUP,{},certificate_terms(goal),{},std::move(*proof)});
        }
        if(!root)return {};
        auto full=add({Rule::Weaken,{*root},std::vector<Term>(goal.assumptions.begin(),goal.assumptions.end())});
        auto cert=compact_certificate(theory_,nodes_,full,goal,budget_.limits());
        if(!Kernel().check(theory_,cert,policy,budget_.limits()))return {};
        return cert;
    }
};
}
