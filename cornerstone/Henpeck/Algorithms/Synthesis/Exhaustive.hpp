#pragma once
#include "Synthesis.hpp"
namespace henpeck::algorithms::synthesis {
// Independent exhaustive grammar frontier, used for evidence checking, not
// the CEGIS search. A height bound is part of the certified proposition.
struct Frontier {std::set<p::Term> candidates;bool grammar_finite=false;};
inline Frontier exhaustive_frontier(const CheckedGrammar& grammar,std::size_t height,p::Budget& b){
    p::bounded(height<=std::min<std::size_t>(32,b.limits().depth),"frontier height limit");
    const auto& nts=grammar.query().grammar.nonterminals;
    std::vector<std::set<p::Term>> prior(nts.size());
    std::vector<std::size_t> max_depth(nts.size());
    std::size_t prior_cells=0;
    for(std::size_t h=1;h<=height;++h){
        std::vector<std::set<p::Term>> next(nts.size());
        std::size_t bytes=0,cells=0;
        auto insert=[&](std::size_t i,const p::Term& x){
            b.tick();
            if(next[i].count(x))return false;
            p::bounded(cells<b.limits().nodes&&x.key().size()<=b.limits().bytes-bytes,"frontier storage limit");
            ++cells;bytes+=x.key().size();next[i].insert(x);
            max_depth[i]=std::max(max_depth[i],x.depth());return true;
        };
        for(std::size_t i=0;i<nts.size();++i)if(grammar.live(i))for(const auto& r:nts[i].productions){
            b.tick();
            if(r.terminal){insert(i,*r.terminal);continue;}
            if(!r.op)continue;
            const auto& a=prior[grammar.id(r.children[0])];
            if(r.children.size()==1){for(const auto& x:a)insert(i,p::Term::apply(*r.op,{x}));}
            else for(const auto& x:a)for(const auto& y:prior[grammar.id(r.children[1])])
                insert(i,p::Term::apply(*r.op,{x,y}));
        }
        // References bind no syntax: compute their whole least closure.
        bool changed=true;
        while(changed){
            changed=false;
            for(std::size_t i=0;i<nts.size();++i)if(grammar.live(i))for(const auto& r:nts[i].productions){
                b.tick();if(r.op||r.terminal)continue;
                auto j=grammar.id(r.children[0]);if(i==j)continue;
                for(const auto& x:next[j])changed|=insert(i,x);
            }
        }
        // These cumulative frontiers grow monotonically.
        if(cells==prior_cells)return {std::move(next[grammar.start()]),true};
        prior_cells=cells;
        prior=std::move(next);
    }
    // Test closure at the requested bound, without constructing its next
    // layer. An operator can add a taller term exactly when a child is
    // already at the bound and every child has some term.
    bool closed=height>0;
    for(std::size_t i=0;i<nts.size()&&closed;++i)if(grammar.live(i)){
        for(const auto& r:nts[i].productions){
            b.tick();if(!r.op)continue;
            bool nonempty=true,at_bound=false;
            for(const auto& child:r.children){
                const auto depth=max_depth[grammar.id(child)];
                nonempty&=depth!=0;
                at_bound|=depth==height;
            }
            if(nonempty&&at_bound){closed=false;break;}
        }
    }
    return {std::move(prior[grammar.start()]),closed};
}
enum class ExhaustiveVerdict {Unknown,NoSolutionWithinHeight,MinimumHeight};
struct ExhaustiveEvidence {
    ExhaustiveVerdict verdict=ExhaustiveVerdict::Unknown;
    std::size_t height=0;
    bool entire_grammar=false; // the productive, start-reachable grammar reached a fixed point
    std::map<p::Term,p::Values> refutations;
    std::optional<p::Term> candidate;
    std::optional<p::Certificate> proof;
};
struct ExhaustiveResult {
    p::Diagnostic diagnostic{p::Status::Unknown,"no exhaustive certificate",{}};
    ExhaustiveEvidence evidence;
};
inline void count_refutation(const p::Term& term,const p::Values& values,std::size_t& bytes,p::Budget& b){
    auto add=[&](std::size_t n){
        b.tick();p::bounded(n<=b.limits().bytes-bytes,"refutation table byte limit");bytes+=n;
    };
    add(term.key().size());
    for(const auto& [v,n]:values){
        add(v.key().size());
        add(n.bit_length()/8+1);
    }
}
inline p::Diagnostic check_exhaustive(const p::Theory& t,const Query& query,const ExhaustiveEvidence& e,
                                      const p::Policy& policy={},p::Limits limits={}){
    try{
        p::require(t.logic()==p::Logic::ClassicalHOL&&t.axioms().empty(),"model evidence requires axiom-free classical HOL");
        p::require(e.height>0,"invalid exhaustive height");
        p::bounded(e.height<=std::min<std::size_t>(32,limits.depth),"exhaustive height limit");
        p::Budget b(limits);CheckedGrammar grammar(query,t,b);
        const bool optimal=e.verdict==ExhaustiveVerdict::MinimumHeight;
        p::require(optimal||e.verdict==ExhaustiveVerdict::NoSolutionWithinHeight,"missing exhaustive verdict");
        if(optimal){
            p::require(e.candidate&&e.proof&&e.candidate->depth()==e.height,"missing or wrong-height optimum");
            p::require(e.proof->claim==grammar.goal(*e.candidate,b),"wrong synthesis proof claim");
        }else p::require(!e.candidate&&!e.proof,"mixed exhaustion evidence");
        const auto bound=e.height-(optimal?1:0);
        auto frontier=exhaustive_frontier(grammar,bound,b);
        p::require(e.entire_grammar==(!optimal&&frontier.grammar_finite),"invalid unbounded exhaustion claim");
        p::require(e.refutations.size()==frontier.candidates.size(),"incomplete or extraneous refutation table");
        std::size_t bytes=0;
        for(const auto& candidate:frontier.candidates){
            b.tick();auto it=e.refutations.find(candidate);
            p::require(it!=e.refutations.end(),"missing candidate refutation");
            auto goal=grammar.goal(candidate,b);
            p::require(valid_values(query.inputs,it->second,b)&&refutes(normalized(t,goal,b),it->second,b),"invalid candidate counterexample");
            count_refutation(candidate,it->second,bytes,b);
        }
        if(optimal){
            auto local=limits;local.steps-=b.used();
            auto checked=p::Kernel().check(t,*e.proof,policy,local);
            if(!checked)return checked.diagnostic;
            return {p::Status::Checked,"candidate proven; every strictly shallower term refuted",{}};
        }
        return {p::Status::Checked,e.entire_grammar?"entire finite grammar refuted":"all terms within height bound refuted",{}};
    }catch(const p::Error& err){return {err.status(),err.what(),{}};}
    catch(const std::bad_alloc&){return {p::Status::ResourceLimit,"allocation failure",{}};}
}
// Certify a CEGIS candidate's minimal height, or refute every term at a
// requested bound. Witnesses may come from finite evaluation or a supplied
// exact sample bank. Failure to refute even one term is Unknown.
inline ExhaustiveResult certify_exhaustive(const p::Theory& t,const Query& query,std::size_t height,
        const std::optional<p::Term>& candidate={},const std::optional<p::Certificate>& proof={},
        const std::vector<p::Values>& samples={},const p::Policy& policy={},p::Limits limits={}){
    ExhaustiveResult result;
    try{
        p::require(t.logic()==p::Logic::ClassicalHOL&&t.axioms().empty(),"model evidence requires axiom-free classical HOL");
        p::require(height>0&&bool(candidate)==bool(proof),"incomplete optimum input");
        p::bounded(height<=std::min<std::size_t>(32,limits.depth),"exhaustive height limit");
        p::Budget b(limits);CheckedGrammar grammar(query,t,b);
        if(candidate){
            p::require(candidate->depth()==height,"wrong-height optimum");
            p::require(proof->claim==grammar.goal(*candidate,b),"wrong synthesis proof claim");
        }
        auto frontier=exhaustive_frontier(grammar,height-(candidate?1:0),b);
        ExhaustiveEvidence e;e.height=height;e.candidate=candidate;e.proof=proof;
        e.verdict=candidate?ExhaustiveVerdict::MinimumHeight:ExhaustiveVerdict::NoSolutionWithinHeight;
        e.entire_grammar=!candidate&&frontier.grammar_finite;
        p::bounded(samples.size()<=limits.assignments,"sample bank limit");
        const bool infinite_inputs=std::any_of(query.inputs.begin(),query.inputs.end(),[](const auto& v){
            return v.type().kind()==p::Sort::Int||v.type().kind()==p::Sort::Nat;
        });
        const SearchLimits sample_search;
        std::vector<std::vector<p::Integer>> domains;
        bool prepared_domains=false;
        std::size_t bytes=0;
        for(const auto& c:frontier.candidates){
            const auto goal=grammar.goal(c,b);
            const auto normal=normalized(t,goal,b);
            std::optional<p::Values> witness;
            for(const auto& values:samples){
                b.tick();
                if(valid_values(query.inputs,values,b)&&refutes(normal,values,b)){witness=values;break;}
            }
            if(!witness&&infinite_inputs&&limits.assignments>0){
                if(!prepared_domains){domains=sample_domains(query,sample_search,b);prepared_domains=true;}
                witness=sample_counterexample(normal,query,domains,std::min(sample_search.sample_assignments,limits.assignments),b);
            }
            if(!witness){
                try{
                    auto finite=p::finite_decide(t,goal,b);
                    if(finite.status==p::Status::Counterexample){
                        for(const auto& v:query.inputs)finite.witness.emplace(v,p::Integer(0));
                        if(valid_values(query.inputs,finite.witness,b)&&refutes(normal,finite.witness,b))witness=std::move(finite.witness);
                    }
                }catch(const p::Error& err){if(err.status()!=p::Status::Unknown)throw;}
            }
            if(!witness)return result;
            count_refutation(c,*witness,bytes,b);
            e.refutations.emplace(c,std::move(*witness));
        }
        auto local=limits;local.steps-=b.used();
        result.diagnostic=check_exhaustive(t,query,e,policy,local);
        if(result.diagnostic.status==p::Status::Checked)result.evidence=std::move(e);
    }catch(const p::Error& err){result.diagnostic={err.status(),err.what(),{}};}
    catch(const std::bad_alloc&){result.diagnostic={p::Status::ResourceLimit,"allocation failure",{}};}
    return result;
}
}
