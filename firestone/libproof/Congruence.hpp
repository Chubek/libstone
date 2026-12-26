#pragma once
#include "ProofSearch.hpp"
namespace Firestone::proof {
// Ground congruence closure over well-scoped terms. Edges carry concrete proof
// DAG nodes, not an e-class ID or a claimed representative equality.
class CongruenceClosure {
    struct Edge{Term from,to;ProofId proof;};
    Theory theory_;
    Budget budget_;
    std::vector<ProofNode> nodes_;
    std::vector<Edge> edges_;
    std::set<Term> terms_;
    ProofId add(ProofNode n){
        budget_.tick();bounded(nodes_.size()<budget_.limits().nodes,"congruence proof limit");
        nodes_.push_back(std::move(n));return nodes_.size()-1;
    }
    void collect(const Term& t){
        budget_.tick();if(!terms_.insert(t).second)return;
        bounded(terms_.size()<=budget_.limits().nodes,"congruence term limit");
        if(!is_binder(t.op()))for(const auto& a:t.args())collect(a);
    }
    void edge(Term a,Term b,ProofId p){
        edges_.push_back({a,b,p});edges_.push_back({b,a,add({Rule::Sym,{p}})});
    }
    std::optional<ProofId> path(const Term& a,const Term& b){
        if(a==b)return add({Rule::Refl,{}, {a}});
        std::map<Term,std::pair<Term,ProofId>> previous;std::vector<Term> queue{a};
        std::set<Term> seen{a};
        for(std::size_t i=0;i<queue.size();++i){
            for(const auto& e:edges_){
                budget_.tick();if(e.from!=queue[i]||!seen.insert(e.to).second)continue;
                previous.emplace(e.to,std::make_pair(e.from,e.proof));queue.push_back(e.to);
                if(e.to==b){
                    std::vector<ProofId> chain;auto cur=b;
                    while(cur!=a){const auto& step=previous.at(cur);chain.push_back(step.second);cur=step.first;}
                    auto proof=chain.back();
                    for(std::size_t k=chain.size()-1;k>0;--k)proof=add({Rule::Trans,{proof,chain[k-1]}});
                    return proof;
                }
            }
        }
        return {};
    }
    bool connected(const Term& a,const Term& b){
        if(a==b)return true;
        std::vector<Term> queue{a};std::set<Term> seen{a};
        for(std::size_t i=0;i<queue.size();++i)for(const auto& e:edges_){
            budget_.tick();if(e.from!=queue[i]||!seen.insert(e.to).second)continue;
            if(e.to==b)return true;
            queue.push_back(e.to);
        }
        return false;
    }
public:
    explicit CongruenceClosure(const Theory& theory,Limits limits={}):theory_(theory),budget_(limits){}
    std::optional<Certificate> prove(const Judgment& j,const Policy& policy={}){
        budget_=Budget(budget_.limits());nodes_.clear();edges_.clear();terms_.clear();
        theory_.validate(j,budget_);require(j.conclusion.op()==Op::Equal,"congruence goal must be equality");
        for(const auto& a:j.assumptions)if(a.op()==Op::Equal){
            collect(a.args()[0]);collect(a.args()[1]);
            auto p=add({Rule::Assume,{}, {a}});edge(a.args()[0],a.args()[1],p);
        }
        auto l=j.conclusion.args()[0],r=j.conclusion.args()[1];collect(l);collect(r);
        bool changed=true;
        while(changed&&!connected(l,r)){
            changed=false;
            for(auto a=terms_.begin();a!=terms_.end();++a)for(auto b=std::next(a);b!=terms_.end();++b){
                budget_.tick();
                if(a->op()!=b->op()||a->type()!=b->type()||a->args().empty()||is_binder(a->op())||
                   a->args().size()!=b->args().size()||connected(*a,*b))continue;
                bool match=true;
                for(std::size_t i=0;i<a->args().size();++i)
                    if(!connected(a->args()[i],b->args()[i])){match=false;break;}
                if(!match)continue;
                std::vector<ProofId> premises;
                for(std::size_t i=0;i<a->args().size();++i)premises.push_back(*path(a->args()[i],b->args()[i]));
                auto p=add({Rule::Congruence,std::move(premises),{*a,*b}});edge(*a,*b,p);changed=true;
            }
        }
        auto p=path(l,r);if(!p)return {};
        auto root=add({Rule::Weaken,{*p},std::vector<Term>(j.assumptions.begin(),j.assumptions.end())});
        auto cert=compact_certificate(theory_,nodes_,root,j,budget_.limits());
        return Kernel().check(theory_,cert,policy,budget_.limits())?std::optional<Certificate>(std::move(cert)):std::nullopt;
    }
};
}
