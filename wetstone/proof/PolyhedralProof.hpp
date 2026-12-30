#pragma once
#include "Henpeck.hpp"
#include "../abstract-interp/Polyhedron.hpp"
namespace wetstone::proof::henpeck {
// The checked HOL claim is over mathematical integers: rational coefficients
// are scaled by a positive common denominator. A proof does not establish
// a theorem over arbitrary real numbers or machine wraparound semantics.
inline lp::Term integer_inequality(ai::poly::Constraint c,lp::Budget& budget){
    using lp::Op;
    ai::poly::canonicalize(c.rhs);
    mpz_class scale=c.rhs.get_den();
    for(auto& [x,k]:c.coefficients){
        budget.tick();ai::poly::canonicalize(k);
        mpz_class d=k.get_den();mpz_lcm(scale.get_mpz_t(),scale.get_mpz_t(),d.get_mpz_t());
        lp::bounded(mpz_sizeinbase(scale.get_mpz_t(),2)<=budget.limits().bits,"polyhedral coefficient bit limit");
    }
    auto numeral=[&](const ai::poly::Rational& r){
        mpz_class n=r.get_num()*(scale/r.get_den());
        lp::bounded(mpz_sizeinbase(n.get_mpz_t(),2)<=budget.limits().bits,"polyhedral numeral bit limit");
        return lp::Term::number(lp::Integer(n.get_str()));
    };
    lp::Term left=lp::integer(0);
    for(const auto& [x,k]:c.coefficients){
        auto v=lp::Term::free("wet_v"+std::to_string(x),lp::Type::integer());
        left=lp::binary(Op::Add,left,lp::binary(Op::Mul,numeral(k),v));
    }
    return lp::binary(c.strict?Op::Lt:Op::Le,left,numeral(c.rhs));
}
inline lp::Judgment polyhedral_judgment(const ai::poly::Polyhedron& p,const ai::poly::Constraint& conclusion,lp::Limits limits={}){
    lp::Budget budget(limits);lp::Judgment claim{{},integer_inequality(conclusion,budget)};
    if(p.syntactic_bottom())claim.assumptions.insert(lp::Term::truth(false));
    else for(const auto& c:p.constraints())claim.assumptions.insert(integer_inequality(c,budget));
    return claim;
}
inline std::optional<Artifact> certify_integer_bound(const ai::poly::Polyhedron& p,const ai::poly::Constraint& conclusion,lp::Limits limits={}){
    try{return certify_judgment(polyhedral_judgment(p,conclusion,limits),limits);}
    catch(const lp::Error&){return {};}catch(const std::invalid_argument&){return {};}
}
inline bool replay_integer_bound(const ai::poly::Polyhedron& p,const ai::poly::Constraint& conclusion,const Artifact& artifact,lp::Limits limits={}){
    try{return replay_judgment(polyhedral_judgment(p,conclusion,limits),artifact,limits);}
    catch(const lp::Error&){return false;}catch(const std::invalid_argument&){return false;}
}
}
