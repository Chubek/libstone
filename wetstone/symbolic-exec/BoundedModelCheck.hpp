#pragma once
#include "SymbolicExec.hpp"
namespace wetstone::symbolic {
struct BMCResult {bool has_counterexample=false;bool inconclusive=false;std::size_t paths_checked=0;};
inline BMCResult check_assertions(const ir::Function& f,Solver& solver,std::size_t budget=1000){
    auto run=execute(f,&solver,budget);BMCResult out;
    out.inconclusive=run.truncated||run.approximate;
    for(const auto& assertion:run.assertions){
        ++out.paths_checked;
        auto answer=solver.check(assertion.violation);
        if(answer.status==CheckResult::Sat){
            if(assertion.approximate)out.inconclusive=true;
            else out.has_counterexample=true;
        }
        if(answer.status==CheckResult::Unknown)out.inconclusive=true;
    }
    return out;
}
}
