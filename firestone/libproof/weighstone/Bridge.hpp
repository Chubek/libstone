#pragma once
#include "../LinearSearch.hpp"
#include <Weighstone/CCINT/ProofCertificate.hpp>
namespace Firestone::proof::weighstone_bridge {
// CCINT is a proposal generator, not part of the proof kernel. Its exact row
// ordering is reconstructed from the HOL claim, not supplied by an outside solver.
inline std::optional<Certificate> prove(const Theory& theory,const Judgment& claim,
                                       const Policy& policy={},Limits limits={}){
    namespace cc=::weighstone::ccint;
    Budget b(limits);theory.validate(claim,b);
    auto rows=linear_rows(claim,b);std::map<Term,std::string> names;
    for(const auto& row:rows)for(const auto& term:row.coefficients)
        if(!names.count(term.first))names.emplace(term.first,"v"+std::to_string(names.size()));
    std::vector<std::string> variables;
    for(const auto& p:names)variables.push_back(p.second);
    cc::Polyhedron domain(variables);
    for(const auto& row:rows){
        cc::LinearExpr lhs(cc::BigInt(row.constant.to_string()));
        for(const auto& p:row.coefficients)lhs+=cc::LinearExpr::variable(names.at(p.first),cc::BigInt(p.second.to_string()));
        domain.add({std::move(lhs),cc::Relation::less_equal,0});
    }
    cc::AnalysisBudget search;search.max_constraints=std::min<std::size_t>(limits.nodes,4096);search.max_points=limits.assignments;
    auto witness=cc::certify_unsat(domain,search);
    if(!witness)return {};
    std::vector<Integer> weights;
    for(const auto& w:witness->multipliers){
        b.tick();auto value=w.str();bounded(value.size()<=1300,"CCINT certificate weight limit");
        weights.push_back(checked_integer(Integer(value),b));
    }
    return run_tactic(linear_tactic(std::move(weights)),theory,claim,policy,limits);
}
}
