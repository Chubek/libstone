#pragma once
#include "General.hpp"
namespace henpeck::algorithms::synthesis::general {
// Each advance uses a fresh explicit budget and checks one derivation
// horizon. Unknown and infeasible-at-height advance the horizon; resource
// exhaustion leaves the same horizon available for retry. A caller can
// keep stepping without a predetermined search horizon, or stop at any time.
struct DeepeningStep {std::size_t height;Outcome outcome;};
template<class CostModel=Cost>
class Deepening {
    p::Theory theory_;
    Domain domain_;
    Problem problem_;
    CostModel cost_;
    Strategy strategy_;
    p::Policy policy_;
    std::size_t next_=1;
public:
    Deepening(p::Theory theory,Domain domain,Problem problem,CostModel cost={},Strategy strategy={},p::Policy policy={})
        :theory_(std::move(theory)),domain_(std::move(domain)),problem_(std::move(problem)),
         cost_(std::move(cost)),strategy_(std::move(strategy)),policy_(std::move(policy)){}
    std::size_t next_height()const{return next_;}
    DeepeningStep advance(p::Limits limits={}){
        DeepeningStep step{next_,{}};
        try{
            Plan plan(theory_,domain_,next_,limits);
            step.outcome=solve(plan,problem_,cost_,strategy_,policy_,limits);
            if(step.outcome.diagnostic.status!=p::Status::ResourceLimit&&step.outcome.diagnostic.status!=p::Status::Error){
                p::bounded(next_<std::numeric_limits<std::size_t>::max(),"deepening horizon overflow");++next_;
            }
        }catch(const p::Error& e){step.outcome={{e.status(),e.what(),{}},{}};}
        catch(const std::bad_alloc&){step.outcome={{p::Status::ResourceLimit,"allocation failure",{}},{}};}
        return step;
    }
};
}
