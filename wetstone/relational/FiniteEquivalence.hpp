#pragma once
#include "../proof/Finite.hpp"
#include "../symbolic-exec/SymbolicExec.hpp"
namespace wetstone::relational {
// Equivalence of pure expressions over an explicit finite input domain.
inline proof::Result equivalent(const symbolic::Expr& a,const symbolic::Expr& b,const proof::Domain& domain,std::size_t budget=100000){
    if(a.sort!=b.sort)throw std::invalid_argument("incompatible sorts");
    return proof::finite_check(domain,[&](const proof::Bindings& env)->std::optional<bool>{
        auto x=symbolic::evaluate(a,env),y=symbolic::evaluate(b,env);if(!x||!y)return {};return *x==*y;
    },budget);
}
}
