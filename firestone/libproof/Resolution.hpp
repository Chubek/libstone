#pragma once
#include "Judgment.hpp"
namespace Firestone::proof {
using Literal = std::int32_t;
using Clause = std::vector<Literal>;
using CNF = std::vector<Clause>;
inline std::size_t variable(Literal l) {
    require(l != 0 && l != std::numeric_limits<Literal>::min(), "invalid SAT literal");
    return static_cast<std::size_t>(l < 0 ? -l : l);
}
inline Clause canonical_clause(Clause c, std::size_t variables, Budget& budget) {
    budget.tick(c.size()+1);
    for (auto l : c) require(variable(l) <= variables, "SAT variable out of range");
    std::sort(c.begin(),c.end()); c.erase(std::unique(c.begin(),c.end()),c.end()); return c;
}
inline Clause resolve(const Clause& a,const Clause& b,Literal pivot,std::size_t variables,Budget& budget) {
    require(variable(pivot)<=variables,"invalid resolution pivot");
    auto left=canonical_clause(a,variables,budget),right=canonical_clause(b,variables,budget);
    require(std::binary_search(left.begin(),left.end(),pivot) && std::binary_search(right.begin(),right.end(),-pivot),"missing resolution pivot");
    Clause result;
    for (auto l:left) if(l!=pivot) result.push_back(l);
    for (auto l:right) if(l!=-pivot) result.push_back(l);
    return canonical_clause(std::move(result),variables,budget);
}
// Unit propagation with the negation of the candidate. A contradiction is
// sufficient for reverse unit propagation (RUP); no solver is trusted.
inline bool rup(const CNF& cnf,const Clause& candidate,std::size_t variables,Budget& budget) {
    bounded(variables<=budget.limits().nodes,"SAT variable limit");
    auto clause=canonical_clause(candidate,variables,budget);
    std::vector<int> values(variables+1,0);
    const auto set=[&](Literal l) {
        auto v=variable(l); require(v<=variables,"SAT variable out of range");
        int sign=l>0?1:-1;
        if(values[v]==-sign)return false;
        values[v]=sign;return true;
    };
    for(auto l:clause) if(!set(-l))return true;
    bool changed=true;
    while(changed){
        changed=false;
        for(const auto& input:cnf){
            // A clause is a set of literals: repeated occurrences must not
            // turn a unit clause into a seemingly non-unit clause.
            auto row=canonical_clause(input,variables,budget);
            bool sat=false; Literal last=0;std::size_t unset=0;
            // Validate even literals that occur after a satisfied literal.
            for(auto l:row){
                auto v=variable(l);require(v<=variables,"SAT variable out of range");
                if(values[v]==(l>0?1:-1))sat=true;
                if(values[v]==0){last=l;++unset;}
            }
            if(sat)continue;
            if(unset==0)return true;
            if(unset==1){if(!set(last))return true;changed=true;}
        }
    }
    return false;
}
struct PropositionalEncoding { CNF clauses; std::map<Term,Literal> variables; };
inline Literal encode_boolean(const Term& t,PropositionalEncoding& e,Budget& budget) {
    budget.tick();require(t.type()==Type::boolean(),"not a propositional formula");
    auto found=e.variables.find(t);if(found!=e.variables.end())return found->second;
    bounded(e.variables.size()<budget.limits().nodes && e.variables.size()<static_cast<std::size_t>(std::numeric_limits<Literal>::max()),"SAT variable limit");
    auto v=static_cast<Literal>(e.variables.size()+1);
    e.variables.emplace(t,v);
    auto add=[&](Clause c){budget.tick(c.size()+1); bounded(e.clauses.size()<budget.limits().nodes,"CNF clause limit");e.clauses.push_back(std::move(c));};
    if(t.op()==Op::True)add({v});
    else if(t.op()==Op::False)add({-v});
    else if(t.op()==Op::Not){
        auto x=encode_boolean(t.args()[0],e,budget);add({-v,-x});add({v,x});
    } else if(t.op()==Op::And||t.op()==Op::Or||t.op()==Op::Imp||
              (t.op()==Op::Equal && t.args()[0].type()==Type::boolean())){
        auto x=encode_boolean(t.args()[0],e,budget),y=encode_boolean(t.args()[1],e,budget);
        if(t.op()==Op::And){add({-v,x});add({-v,y});add({v,-x,-y});}
        else if(t.op()==Op::Or){add({v,-x});add({v,-y});add({-v,x,y});}
        else if(t.op()==Op::Imp){add({v,x});add({v,-y});add({-v,-x,y});}
        else {add({-v,-x,y});add({-v,x,-y});add({v,x,y});add({v,-x,-y});}
    }
    // Other well-typed boolean terms are opaque propositional atoms.
    return v;
}
inline PropositionalEncoding encode_refutation(const Judgment& j,Budget& budget) {
    PropositionalEncoding e;
    for(const auto& a:j.assumptions){auto v=encode_boolean(a,e,budget);e.clauses.push_back({v});}
    auto v=encode_boolean(j.conclusion,e,budget);e.clauses.push_back({-v});
    bounded(e.clauses.size()<=budget.limits().nodes,"CNF clause limit");
    return e;
}
inline bool verify_rup_encoding(CNF clauses,std::size_t variables,const CNF& additions,Budget& budget){
    bounded(additions.size()<=budget.limits().nodes,"RUP step limit");
    if(additions.empty()||!additions.back().empty())return false;
    for(const auto& step:additions){
        auto clause=canonical_clause(step,variables,budget);
        if(!rup(clauses,clause,variables,budget))return false;
        clauses.push_back(std::move(clause));
    }
    return true;
}
inline bool verify_rup(const Judgment& j,const CNF& additions,Budget& budget){
    auto e=encode_refutation(j,budget);return verify_rup_encoding(std::move(e.clauses),e.variables.size(),additions,budget);
}
// Addition-only RAT replay. For a non-RUP addition, its first literal is the
// pivot and each resolvent against an active clause containing the opposite
// pivot must be RUP. This preserves satisfiability, not arbitrary entailment.
inline bool verify_rat_encoding(CNF clauses,std::size_t variables,const CNF& additions,Budget& budget){
    bounded(additions.size()<=budget.limits().nodes,"RAT step limit");
    if(additions.empty()||!additions.back().empty())return false;
    for(const auto& step:additions){
        auto row=canonical_clause(step,variables,budget);
        if(!rup(clauses,row,variables,budget)){
            if(step.empty())return false;
            auto pivot=step.front();
            for(const auto& other:clauses){
                budget.tick(other.size()+1);
                if(std::find(other.begin(),other.end(),-pivot)==other.end())continue;
                auto resolvent=resolve(row,other,pivot,variables,budget);
                if(!rup(clauses,resolvent,variables,budget))return false;
            }
        }
        clauses.push_back(std::move(row));
    }
    return true;
}
inline bool verify_rat(const Judgment& j,const CNF& additions,Budget& budget){
    auto e=encode_refutation(j,budget);return verify_rat_encoding(std::move(e.clauses),e.variables.size(),additions,budget);
}
// Bounded Davis-Putnam resolution proof generation. Every emitted resolvent
// is independently replayed as a RUP addition by the kernel.
inline std::optional<CNF> generate_rup_encoding(CNF clauses,std::size_t variables,Budget& budget){
    CNF proof;std::set<Clause> known;
    for(auto& c:clauses){c=canonical_clause(std::move(c),variables,budget);known.insert(c);}
    if(known.count({}))return CNF{{}};
    for(std::size_t v=1;v<=variables;++v){
        auto p=static_cast<Literal>(v);CNF pos,neg;
        std::set<Clause> next;
        for(const auto& c:known){
            budget.tick(c.size()+1);
            bool a=std::binary_search(c.begin(),c.end(),p),b=std::binary_search(c.begin(),c.end(),-p);
            if(a&&!b)pos.push_back(c);else if(b&&!a)neg.push_back(c);else if(!a&&!b)next.insert(c);
        }
        for(const auto& a:pos)for(const auto& b:neg){
            auto c=resolve(a,b,p,variables,budget);
            bool tautology=false;
            for(auto l:c)if(std::binary_search(c.begin(),c.end(),-l)){tautology=true;break;}
            if(tautology)continue;
            if(next.insert(c).second && !known.count(c)){
                bounded(proof.size()<budget.limits().nodes,"resolution proof limit");proof.push_back(c);
            }
            if(c.empty()){
                if(proof.empty()||!proof.back().empty())proof.push_back({});
                return proof;
            }
        }
        known=std::move(next);bounded(known.size()<=budget.limits().nodes,"resolution clause limit");
    }
    return std::nullopt;
}
inline std::optional<CNF> generate_rup(const Judgment& j,Budget& budget){
    auto e=encode_refutation(j,budget);return generate_rup_encoding(std::move(e.clauses),e.variables.size(),budget);
}
}
