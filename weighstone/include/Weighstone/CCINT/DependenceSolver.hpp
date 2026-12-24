#pragma once
#include "Loop.hpp"
#include "Counterexample.hpp"

namespace weighstone::ccint {
inline LinearExpr rename_affine(const LinearExpr& expr,const std::map<std::string,std::string>& names){
    LinearExpr out(expr.constant());
    for(const auto&[v,a]:expr.terms()){
        auto it=names.find(v);if(it==names.end())throw std::invalid_argument("missing affine rename");out+=LinearExpr::variable(it->second,a);
    }
    return out;
}
struct DependenceRelation {
    std::size_t source,target;
    std::map<std::string,std::string> source_names,target_names;
    Polyhedron domain; // source/target iteration coordinates, equal address, original order
};
struct SymbolicDependences {
    Verdict complete;
    std::vector<std::string> coordinates;
    std::size_t statements=0;
    std::vector<DependenceRelation> relations;
};
struct SymbolicDependenceBudget {AnalysisBudget analysis;std::size_t max_relations=4096,max_pairs=1000000;};
// Build exact affine relations (possibly empty) for every potentially ordered
// conflicting memory-access pair. Same alias assumptions as analyze_dependences.
// The construction is symbolic: it does not enumerate every iteration.
inline SymbolicDependences build_dependence_relations(const Polyhedron& domain,
        const std::vector<AffineAccess>& accesses,SymbolicDependenceBudget budget={}){
    SymbolicDependences out{{Decision::proven,"complete affine conflict relations"},domain.variables(),accesses.size(),{}};
    std::map<std::string,std::size_t> ranks;
    for(const auto& access:accesses){
        if(access.subscript.inputs()!=domain.variables())throw std::invalid_argument("dependence coordinate mismatch");
        if(access.object.empty()){out.complete={Decision::unknown,"unresolved alias identity"};return out;}
        auto [it,inserted]=ranks.emplace(access.object,access.subscript.outputs().size());
        if(!inserted&&it->second!=access.subscript.outputs().size())throw std::invalid_argument("inconsistent access rank");
    }
    std::map<std::string,std::string> from,to;std::vector<std::string> vars;
    for(std::size_t i=0;i<domain.variables().size();++i){auto n="source:"+std::to_string(i);from[domain.variables()[i]]=n;vars.push_back(n);}
    for(std::size_t i=0;i<domain.variables().size();++i){auto n="target:"+std::to_string(i);to[domain.variables()[i]]=n;vars.push_back(n);}
    Polyhedron both(vars);
    auto limit=[&]{out.complete={Decision::unknown,"symbolic dependence relation budget exhausted"};out.relations.clear();return out;};
    if(domain.constraints().size()>budget.analysis.max_constraints/2||
       BigInt(accesses.size())*accesses.size()>budget.max_pairs)return limit();
    for(const auto& c:domain.constraints()){
        both.add({rename_affine(c.lhs,from),c.relation,c.rhs});
        both.add({rename_affine(c.lhs,to),c.relation,c.rhs});
    }
    for(std::size_t s=0;s<accesses.size();++s)for(std::size_t t=0;t<accesses.size();++t){
        const auto&a=accesses[s];const auto&b=accesses[t];
        if(a.object!=b.object||(!a.write&&!b.write))continue;
        if(a.subscript.outputs().size()>budget.analysis.max_constraints-both.constraints().size())return limit();
        auto equal=both;
        for(std::size_t d=0;d<a.subscript.outputs().size();++d)equal.add({
            rename_affine(a.subscript.outputs()[d],from)-rename_affine(b.subscript.outputs()[d],to),Relation::equal,0});
        for(std::size_t axis=0;axis<domain.variables().size();++axis){
            if(out.relations.size()>=budget.max_relations||equal.constraints().size()>=budget.analysis.max_constraints)return limit();
            auto difference=LinearExpr::variable(from.at(domain.variables()[axis]))-LinearExpr::variable(to.at(domain.variables()[axis]));
            auto branch=equal;branch.add({difference,Relation::less_equal,-1});
            out.relations.push_back({s,t,from,to,std::move(branch)});
            equal.add({difference,Relation::equal,0});
        }
        // Within one iteration the access list determines statement ordering.
        if(s<t){if(out.relations.size()>=budget.max_relations)return limit();out.relations.push_back({s,t,from,to,std::move(equal)});}
    }
    return out;
}
inline ProofResult prove_independent(const SymbolicDependences& relations,AnalysisBudget budget={}){
    if(!relations.complete.is_proven())return {ProofStatus::Unknown,{},relations.complete.reason};
    bool unknown=false;
    for(const auto& relation:relations.relations){
        if(relation.domain.is_empty(budget).is_proven()||strengthen_box(relation.domain,budget).is_empty(budget).is_proven())continue;
        if(auto witness=integer_witness(relation.domain,budget))return {ProofStatus::Refuted,witness,"ordered conflicting access pair"};
        unknown=true;
    }
    return unknown?ProofResult{ProofStatus::Unknown,{},"unresolved conflict relation"}:
                   ProofResult{ProofStatus::Proven,{},"all conflict relations empty"};
}
}
