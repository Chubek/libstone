#pragma once
#include "Congruence.hpp"
namespace Firestone::proof {
struct Simplification {Term result;Certificate proof;};
class Simplifier {
    Theory theory_;
    Limits limits_;
public:
    explicit Simplifier(const Theory& theory,Limits limits={}):theory_(theory),limits_(limits){}
    Simplification simplify(const Term& term,const Context& equations={},const Policy& policy={})const{
        Budget b(limits_);theory_.validate(term,b);
        auto normal=normalize(theory_,term,b);std::vector<ProofNode> nodes{{Rule::Convert,{}, {term,normal}}};
        auto root=ProofId(0);auto current=normal;
        // Exact, size/key-decreasing rules; no heuristic equality assumed.
        auto decreases=[](const Term& left,const Term& right){return std::make_pair(right.key().size(),right.key())<std::make_pair(left.key().size(),left.key());};
        const auto rewrite=[&](auto&& self,const Term& t,std::size_t depth)->Term{
            b.tick();b.depth(depth);Term result=t;
            if(!is_binder(t.op())&&!t.args().empty()){
                std::vector<Term> children;for(const auto& a:t.args())children.push_back(self(self,a,depth+1));
                result=rebuild(t,std::move(children));
            }
            for(const auto& eq:equations){
                b.tick();require(eq.op()==Op::Equal,"simplifier requires equations");
                if(eq.args()[0]==result&&decreases(result,eq.args()[1]))return self(self,eq.args()[1],depth+1);
                if(eq.args()[1]==result&&decreases(result,eq.args()[0]))return self(self,eq.args()[0],depth+1);
            }
            return result;
        };
        auto candidate=rewrite(rewrite,current,1);
        if(candidate!=current){
            CongruenceClosure closure(theory_,limits_);
            auto cert=closure.prove({equations,equal(current,candidate)},policy);
            if(cert){
                auto offset=nodes.size();
                bounded(cert->nodes.size()+offset<limits_.nodes,"simplification proof limit");
                for(auto n:cert->nodes){for(auto& x:n.premises)x+=offset;nodes.push_back(std::move(n));}
                nodes.emplace_back(Rule::Trans,std::vector<ProofId>{root,offset+cert->root});root=nodes.size()-1;current=candidate;
            }
        }
        nodes.emplace_back(Rule::Weaken,std::vector<ProofId>{root},std::vector<Term>(equations.begin(),equations.end()));root=nodes.size()-1;
        auto proof=certificate(theory_,std::move(nodes),root,{equations,equal(term,current)},limits_);
        require(bool(Kernel().check(theory_,proof,policy,limits_)),"simplifier replay failed");
        return {std::move(current),std::move(proof)};
    }
};
}
