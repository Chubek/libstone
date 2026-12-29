#pragma once
#include "General.hpp"
namespace henpeck::algorithms::synthesis::general {
// An inverse relation can be verified as exactly the graph of a typed
// operator. Free variables are universally interpreted by the HOL kernel;
// no extra assumptions or trusted axioms are silently added.
inline bool verify_inverse(const p::Theory& t,const Rule& rule,const p::Term& result,
                           const p::Term& inverse_relation,const p::Certificate& cert,
                           const p::Policy& policy={},p::Limits limits={}){
    try{
        p::Budget b(limits);
        t.validate(rule.semantics,b);t.validate(result,b);t.validate(inverse_relation,b);
        p::require(result.op()==p::Op::Free&&result.type()==rule.semantics.type()&&inverse_relation.type()==p::Type::boolean(),"inverse relation type mismatch");
        std::set<p::Term> vars;p::collect_free(rule.semantics,vars,b);
        p::require(vars.insert(result).second,"inverse result must be fresh");
        free_in(inverse_relation,vars,b);
        p::Judgment goal{{},p::equal(inverse_relation,p::equal(rule.semantics,result))};
        if(cert.claim!=goal)return false;
        limits.steps-=b.used();return bool(p::Kernel().check(t,cert,policy,limits));
    }catch(const p::Error&){return false;}
}
using Inverse=std::function<std::vector<std::vector<p::Term>>(const Problem&,const p::Limits&)>;
// A root-rule inverse proposes child tuples. This is a reusable operator
// deduction adapter; the ordinary solver checks resulting membership and
// candidate proof. The callback need not be complete, and cannot prune.
inline Witness root_witness(std::size_t target,std::size_t rule_index,Inverse inverse){
    return [target,rule_index,inverse=std::move(inverse)](const Plan& plan,const Problem& problem,const p::Limits& limits){
        p::require(target<plan.domain().targets.size()&&bool(inverse),"invalid witness target");
        const auto& spec=plan.domain().targets[target];
        auto category=std::find_if(spec.categories.begin(),spec.categories.end(),[&](const auto& c){return c.name==spec.start;});
        p::require(category!=spec.categories.end()&&rule_index<category->rules.size(),"unknown witness rule");
        const auto& rule=category->rules[rule_index];
        auto tuples_=inverse(problem,limits);p::bounded(tuples_.size()<=limits.nodes,"inverse tuple count limit");
        p::Budget b(limits);Frontier preferred;
        for(const auto& tuple:tuples_){
            b.tick();if(tuple.size()!=rule.holes.size())continue;
            p::Substitution args;bool typed=true;
            for(std::size_t j=0;j<tuple.size();++j){
                if(tuple[j].type()!=rule.holes[j].variable.type()){typed=false;break;}
                args.emplace(rule.holes[j].variable,tuple[j]);
            }
            if(!typed)continue;
            auto term=p::substitute(rule.semantics,args,b);
            if(plan.frontiers()[target].count(term))preferred.insert(std::move(term));
        }
        std::vector<Candidate> out;Candidate current;std::size_t bytes=0;
        auto expand=[&](auto&& self,std::size_t i)->void{
            b.tick();b.depth(i+1);
            if(i==plan.frontiers().size()){
                p::bounded(out.size()<limits.nodes,"witness result limit");
                for(const auto& x:current){
                    p::bounded(x.key().size()<=limits.bytes-bytes,"witness byte limit");bytes+=x.key().size();
                }
                out.push_back(current);return;
            }
            for(const auto& x:(i==target?preferred:plan.frontiers()[i])){
                current.push_back(x);self(self,i+1);current.pop_back();
            }
        };
        expand(expand,0);return out;
    };
}
}
