#pragma once
#include "Polyhedron.hpp"

namespace weighstone::ccint {
namespace projection_detail {
struct Inequality {LinearExpr lhs;BigInt rhs;};
inline std::vector<Inequality> inequalities(const Polyhedron& p){
    std::vector<Inequality> out;
    for(const auto& c:p.constraints()){
        if(c.relation!=Relation::greater_equal)out.push_back({c.lhs,c.rhs});
        if(c.relation!=Relation::less_equal)out.push_back({-c.lhs,-c.rhs});
    }
    return out;
}
inline BigInt coefficient(const LinearExpr& e,const std::string& name){
    auto it=e.terms().find(name);return it==e.terms().end()?BigInt(0):it->second;
}
inline Inequality normalize(Inequality row){
    BigInt g=0;for(const auto&[name,a]:row.lhs.terms()){(void)name;g=gcd(g,a);}
    if(g<=1)return row;
    LinearExpr lhs;
    for(const auto&[name,a]:row.lhs.terms())lhs+=LinearExpr::variable(name,BigInt(a/g));
    return {std::move(lhs),floor_div(row.rhs-row.lhs.constant(),g)};
}
}
struct ProjectionResult {std::optional<Polyhedron> domain;bool exact=false;std::string reason;};
// Integer-strengthened Fourier-Motzkin. Exact when one bound direction
// consists entirely of unit coefficients (or is absent); otherwise the
// returned polyhedron is a sound overapproximation, explicitly flagged.
inline ProjectionResult project_integer(const Polyhedron& domain,const std::vector<std::string>& eliminate,AnalysisBudget budget={}){
    auto vars=domain.variables();std::set<std::string> seen;
    for(const auto& name:eliminate){
        if(!seen.insert(name).second||std::find(vars.begin(),vars.end(),name)==vars.end())throw std::invalid_argument("invalid projection coordinate");
    }
    if(domain.constraints().size()>budget.max_constraints)return {{},false,"projection budget exhausted"};
    auto rows=projection_detail::inequalities(domain);
    if(rows.size()>budget.max_constraints)return {{},false,"projection budget exhausted"};
    for(auto& row:rows)row=projection_detail::normalize(std::move(row));
    bool exact=true;
    for(const auto& name:eliminate){
        std::vector<const projection_detail::Inequality*> positive,negative;
        std::vector<projection_detail::Inequality> next;
        bool pos_unit=true,neg_unit=true;
        for(const auto& row:rows){
            auto a=projection_detail::coefficient(row.lhs,name);
            if(a>0){positive.push_back(&row);pos_unit&=a==1;}
            else if(a<0){negative.push_back(&row);neg_unit&=a==-1;}
            else next.push_back(row);
        }
        exact&=pos_unit||neg_unit;
        if(next.size()>budget.max_constraints||
            (!negative.empty()&&positive.size()>(budget.max_constraints-next.size())/negative.size()))
            return {{},false,"projection budget exhausted"};
        for(auto p:positive)for(auto n:negative){
            const BigInt a=projection_detail::coefficient(p->lhs,name),b=-projection_detail::coefficient(n->lhs,name);
            next.push_back(projection_detail::normalize({p->lhs.scale(b)+n->lhs.scale(a),b*p->rhs+a*n->rhs}));
        }
        rows=std::move(next);vars.erase(std::find(vars.begin(),vars.end(),name));
    }
    Polyhedron result(vars);for(auto& r:rows)result.add({std::move(r.lhs),Relation::less_equal,std::move(r.rhs)});
    return {std::move(result),exact,exact?"exact integer projection":"integer projection overapproximation"};
}
// Recover relationally implied unary bounds by projection. All added bounds
// are valid even when integer projection is not exact.
inline Polyhedron strengthen_box(const Polyhedron& domain,AnalysisBudget budget={}){
    auto result=domain;
    for(const auto& keep:domain.variables()){
        std::vector<std::string> others;for(const auto& v:domain.variables())if(v!=keep)others.push_back(v);
        auto p=project_integer(domain,others,budget);if(!p.domain)continue;
        for(const auto& c:p.domain->constraints()){
            if(result.constraints().size()>=budget.max_constraints)return result;
            result.add(c);
        }
    }
    return result;
}
struct FiniteProjection{Verdict complete;std::vector<std::string> variables;std::vector<IntegerPoint> points;};
// Exact finite projection, including relational boxes inferred above. This
// representation retains holes and modular constraints which a single
// convex polyhedron cannot express.
inline FiniteProjection project_finite(const Polyhedron& domain,const std::vector<std::string>& eliminate,AnalysisBudget budget={}){
    std::set<std::string> removed;
    for(const auto& v:eliminate)if(!removed.insert(v).second||
        std::find(domain.variables().begin(),domain.variables().end(),v)==domain.variables().end())throw std::invalid_argument("invalid finite projection coordinate");
    FiniteProjection out;for(const auto& v:domain.variables())if(!removed.contains(v))out.variables.push_back(v);
    auto enumerated=strengthen_box(domain,budget).integer_points(budget);
    out.complete=enumerated.complete;if(!enumerated.complete.is_proven())return out;
    std::set<IntegerPoint> unique;
    for(auto point:enumerated.points){for(const auto& v:removed)point.erase(v);unique.insert(std::move(point));}
    out.points.assign(unique.begin(),unique.end());return out;
}
}
