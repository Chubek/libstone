#pragma once
#include <libproof/LibProof.hpp>
namespace henpeck::solvers {
namespace fp=Firestone::proof;
// Proof-producing ground paramodulation by congruence. Equalities are
// hypotheses, not arbitrary rules; the checker replays equality transport.
inline fp::Tactic equality() {
    return [](const fp::Theory& t,const fp::Judgment& j,const fp::Policy& p,fp::Limits l)->std::optional<fp::Certificate>{
        fp::Budget b(l);t.validate(j,b);
        fp::Context equations;for(const auto& a:j.assumptions)if(a.op()==fp::Op::Equal)equations.insert(a);
        if(equations.empty())return {};
        if(j.conclusion.op()==fp::Op::Equal){if(auto c=fp::CongruenceClosure(t,l).prove(j,p))return c;}
        auto each=l;each.steps=(l.steps-b.used())/(j.assumptions.size()+1);
        for(const auto& a:j.assumptions){
            // Given a proven proposition P, use equality of entire predicate
            // applications P=Q to transport the proof into Q.
            auto c=fp::CongruenceClosure(t,each).prove({equations,fp::equal(a,j.conclusion)},p);
            if(!c)continue;
            auto nodes=c->nodes;
            fp::bounded(nodes.size()<=l.nodes&&l.nodes-nodes.size()>=3,"equality proof node limit");
            auto aid=nodes.size();nodes.emplace_back(fp::Rule::Assume,std::vector<fp::ProofId>{},std::vector<fp::Term>{a});
            nodes.emplace_back(fp::Rule::EqMp,std::vector<fp::ProofId>{c->root,aid});
            auto eid=nodes.size()-1;nodes.emplace_back(fp::Rule::Weaken,std::vector<fp::ProofId>{eid},std::vector<fp::Term>(j.assumptions.begin(),j.assumptions.end()));
            auto root=nodes.size()-1;auto cert=fp::certificate(t,std::move(nodes),root,j,l);
            if(fp::Kernel().check(t,cert,p,l))return cert;
        }
        return {};
    };
}
}
