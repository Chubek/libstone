#include <archcompute/compute.hpp>
#include <Algorithms/Synthesis/Synthesis.hpp>
#include <set>
#include <stdexcept>
namespace archcompute {
namespace {
namespace p=Firestone::proof;
namespace s=henpeck::algorithms::synthesis;
p::Term num(std::uint64_t u){return p::Term::number(p::Integer(std::to_string(u)));}
s::Query request(std::span<const std::uint64_t> scores){
    if(scores.empty()||scores.size()>32)throw std::invalid_argument("invalid synthesis score catalogue");
    s::Nonterminal nt{"Score",p::Type::integer(),{}};
    std::set<std::uint64_t> unique(scores.begin(),scores.end());
    // Each score is a grammar terminal; the exact candidate must be <= every
    // recorded alternative. Henpeck searches, then LibProof replays the claim.
    auto r=p::Term::free("score",p::Type::integer());auto goal=p::Term::truth(true);
    for(auto score:unique){
        if(score>(std::uint64_t{1}<<60))throw std::invalid_argument("score limit");
        auto n=num(score);nt.productions.push_back(s::Production::leaf(n));
        goal=p::conjunction(std::move(goal),p::binary(p::Op::Le,r,n));
    }
    return {{"Score",{std::move(nt)}},{},r,{{},std::move(goal)}};
}
}
SynthChoice synthesize_minimum(std::span<const std::uint64_t> scores){
    auto q=request(scores);s::SearchLimits limits;limits.depth=1;limits.terms=64;limits.verifications=64;limits.attempts=256;limits.sample_assignments=1;
    auto r=s::cegis(p::Theory{},q,limits,p::finite_tactic());
    if(!r.candidate||!r.proof||!s::verify(p::Theory{},q,*r.candidate,*r.proof))throw std::runtime_error("Henpeck failed to synthesize a checked placement score: "+r.diagnostic);
    for(auto score:scores)if(*r.candidate==num(score))return {score,p::serialize(*r.proof)};
    throw std::runtime_error("Henpeck returned an out-of-grammar score");
}
bool verify_minimum(std::span<const std::uint64_t> scores,const SynthChoice& choice){
    try{if(choice.proof.size()>1u<<20)return false;return s::verify(p::Theory{},request(scores),num(choice.minimum),p::deserialize(choice.proof));}
    catch(...){return false;}
}
}
