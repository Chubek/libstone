#pragma once
#include "../contracts/Contract.hpp"
namespace wetstone::invariants {
// Each candidate has a pre-state and a post-state form. Premises encode the
// caller's actual initialization/transition relation, including guards.
struct Candidate {symbolic::Expr before,after;};
struct Result {std::vector<std::size_t> retained;bool complete=true;};
inline Result houdini(symbolic::Solver& solver,const symbolic::PathCondition& initial,
                     const symbolic::PathCondition& transition,const std::vector<Candidate>& candidates,
                     std::size_t budget=10000){
    using symbolic::CheckResult;Result r;
    for(std::size_t i=0;i<candidates.size();++i){
        if(!budget)return {{},false};--budget;
        auto answer=contracts::entails(solver,initial,candidates[i].before);
        if(answer==CheckResult::Unsat)r.retained.push_back(i);else if(answer==CheckResult::Unknown)r.complete=false;
    }
    bool changed=true;
    while(changed){
        changed=false;auto premises=transition;
        for(auto i:r.retained)premises.push_back(candidates[i].before);
        std::vector<std::size_t> keep;
        for(auto i:r.retained){
            if(!budget)return {{},false};--budget;
            auto answer=contracts::entails(solver,premises,candidates[i].after);
            if(answer==CheckResult::Unsat)keep.push_back(i);else {changed=true;if(answer==CheckResult::Unknown)r.complete=false;}
        }
        r.retained=std::move(keep);
    }return r;
}
}
