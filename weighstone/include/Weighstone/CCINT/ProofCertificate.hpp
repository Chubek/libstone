#pragma once
#include "Counterexample.hpp"

namespace weighstone::ccint {
struct UnsatCertificate {std::vector<BigInt> multipliers;};
struct UniversalCertificate {std::vector<UnsatCertificate> negated_branches;};
// A nonnegative integer linear combination of original <= inequalities
// that yields 0 <= negative proves infeasibility independently of search.
inline bool verify_unsat_certificate(const Polyhedron& domain,const UnsatCertificate& certificate){
    const auto rows=projection_detail::inequalities(domain);
    if(rows.size()!=certificate.multipliers.size())return false;
    LinearExpr lhs;BigInt rhs=0;
    for(std::size_t i=0;i<rows.size();++i){
        const auto&w=certificate.multipliers[i];if(w<0)return false;
        lhs+=rows[i].lhs.scale(w);rhs+=rows[i].rhs*w;
    }
    return lhs.terms().empty()&&lhs.constant()>rhs;
}
inline std::optional<UnsatCertificate> certify_unsat(const Polyhedron& domain,AnalysisBudget budget={}){
    if(domain.constraints().size()>budget.max_constraints)return {};
    auto inequalities=projection_detail::inequalities(domain);const auto n=inequalities.size();
    if(n>budget.max_constraints)return {};
    // Dense weight vectors are bounded independently of row count to avoid
    // unbounded quadratic storage; no strengthening/rounding is hidden.
    constexpr std::size_t max_weights=1000000;
    if(n&&n>max_weights/n)return {};
    struct Row{LinearExpr lhs;BigInt rhs;std::vector<BigInt> weights;};
    std::vector<Row> rows;
    for(std::size_t i=0;i<n;++i){std::vector<BigInt>w(n);w[i]=1;rows.push_back({inequalities[i].lhs,inequalities[i].rhs,std::move(w)});}
    for(std::size_t col=0;;++col){
        for(const auto& row:rows)if(row.lhs.terms().empty()&&row.lhs.constant()>row.rhs){
            UnsatCertificate result{row.weights};if(verify_unsat_certificate(domain,result))return result;return {};
        }
        if(col==domain.variables().size())break;
        const auto& v=domain.variables()[col];std::vector<const Row*> pos,neg;std::vector<Row> next;
        for(const auto& row:rows){
            auto a=projection_detail::coefficient(row.lhs,v);
            if(a>0)pos.push_back(&row);else if(a<0)neg.push_back(&row);else next.push_back(row);
        }
        const auto max_rows=n?std::min(budget.max_constraints,max_weights/n):budget.max_constraints;
        if(next.size()>max_rows||(!neg.empty()&&pos.size()>(max_rows-next.size())/neg.size()))return {};
        for(auto p:pos)for(auto q:neg){
            BigInt a=projection_detail::coefficient(p->lhs,v),b=-projection_detail::coefficient(q->lhs,v);
            std::vector<BigInt>w(n);for(std::size_t i=0;i<n;++i)w[i]=b*p->weights[i]+a*q->weights[i];
            next.push_back({p->lhs.scale(b)+q->lhs.scale(a),b*p->rhs+a*q->rhs,std::move(w)});
        }
        rows=std::move(next);
    }
    return {}; // e.g. integer-only contradictions may need stronger evidence
}
inline bool verify_certificate(const Polyhedron& domain,const LinearConstraint& claim,const UniversalCertificate& cert){
    domain.validate(claim.lhs);auto negated=negate_constraint(claim);
    if(negated.size()!=cert.negated_branches.size())return false;
    for(std::size_t i=0;i<negated.size();++i){auto branch=domain;branch.add(negated[i]);if(!verify_unsat_certificate(branch,cert.negated_branches[i]))return false;}
    return true;
}
inline std::optional<UniversalCertificate> certify_universal(const Polyhedron& domain,const LinearConstraint& claim,AnalysisBudget budget={}){
    domain.validate(claim.lhs);UniversalCertificate cert;
    for(const auto& negated:negate_constraint(claim)){auto branch=domain;branch.add(negated);auto proof=certify_unsat(branch,budget);if(!proof)return {};cert.negated_branches.push_back(std::move(*proof));}
    return cert;
}
}
