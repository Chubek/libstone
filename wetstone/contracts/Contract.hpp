#pragma once
#include "../symbolic-exec/Solver.hpp"
#include <set>
namespace wetstone::contracts {
using symbolic::Expr;using symbolic::PathCondition;
struct Region {unsigned argument;std::uint64_t offset,length;friend auto operator<=>(const Region&,const Region&)=default;};
struct Contract {PathCondition requires_,ensures;std::set<Region> reads,writes;};
inline PathCondition violation(PathCondition assumptions,const Expr& conclusion){
    assumptions.push_back(symbolic::logical_not(conclusion));return assumptions;
}
inline symbolic::CheckResult entails(symbolic::Solver& solver,PathCondition premises,const Expr& conclusion){
    return solver.check(violation(std::move(premises),conclusion)).status;
}
inline bool frame_preserved(const Contract& contract,const std::set<Region>& actual){
    for(auto a:actual){bool covered=false;
        for(auto b:contract.writes)if(a.argument==b.argument&&a.offset>=b.offset&&a.offset-b.offset<=b.length&&a.length<=b.length-(a.offset-b.offset)){covered=true;break;}
        if(!covered)return false;
    }return true;
}
}
