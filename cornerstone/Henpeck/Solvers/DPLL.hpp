#pragma once
#include "Sat.hpp"
namespace henpeck::solvers {
namespace fp = Firestone::proof;

// A chronological DPLL refutation search that learns the negated decision
// trail at conflicts. Each learned clause is RUP (unit conflict, or the two
// already-learned child clauses). No learned clause is trusted by Henpeck.
class LegacyDPLL {
    fp::Budget budget_;
    fp::CNF clauses_, additions_;
    std::size_t variables_;
    bool used_=false;
    enum class State { Conflict, Satisfied, Branch };
    struct Propagation {State state; fp::Literal split;};
    Propagation propagate(const fp::Clause& decisions) {
        std::vector<int> values(variables_+1,0);
        auto assign=[&](fp::Literal l){auto v=fp::variable(l);int sign=l>0?1:-1;if(values[v]==-sign)return false;values[v]=sign;return true;};
        for(auto l:decisions){budget_.tick();if(!assign(l))return {State::Conflict,0};}
        bool changed=true;
        while(changed) {
            changed=false;bool all=true;fp::Literal split=0;
            for(const auto& row:clauses_) {
                budget_.tick(row.size()+1);
                bool satisfied=false;std::size_t missing=0;fp::Literal unit=0;
                for(auto l:row){auto v=values[fp::variable(l)];if(v==(l>0?1:-1)){satisfied=true;break;}if(!v){++missing;unit=l;}}
                if(satisfied)continue;
                all=false;if(!missing)return {State::Conflict,0};
                if(missing==1){if(!assign(unit))return {State::Conflict,0};changed=true;}
                else if(!split)split=unit;
            }
            if(!changed)return all?Propagation{State::Satisfied,0}:Propagation{State::Branch,split};
        }
        throw fp::Error("unreachable DPLL state");
    }
    void learn(const fp::Clause& decisions) {
        fp::bounded(additions_.size()<budget_.limits().nodes,"DPLL learnt clause budget");
        fp::bounded(clauses_.size()-additions_.size()<=budget_.limits().nodes,"DPLL initial clause budget");
        fp::Clause learned;learned.reserve(decisions.size());
        for(auto l:decisions)learned.push_back(-l);
        learned=fp::canonical_clause(std::move(learned),variables_,budget_);
        // Independent local verification before accepting into the search.
        fp::require(fp::rup(clauses_,learned,variables_,budget_),"invalid DPLL learned clause");
        clauses_.push_back(learned);additions_.push_back(std::move(learned));
    }
    bool refute(fp::Clause& decisions,std::size_t depth) {
        budget_.tick();budget_.depth(depth);fp::bounded(depth<=fp::structural_depth,"DPLL recursion limit");
        auto p=propagate(decisions);
        if(p.state==State::Satisfied)return false;
        if(p.state==State::Conflict){learn(decisions);return true;}
        fp::require(p.split!=0,"missing DPLL split");
        decisions.push_back(p.split);
        if(!refute(decisions,depth+1)){decisions.pop_back();return false;}
        decisions.back()=-p.split;
        if(!refute(decisions,depth+1)){decisions.pop_back();return false;}
        decisions.pop_back();learn(decisions);return true;
    }
public:
    LegacyDPLL(fp::CNF clauses,std::size_t variables,fp::Limits limits):budget_(limits),clauses_(std::move(clauses)),variables_(variables){
        fp::bounded(variables_<=limits.nodes&&clauses_.size()<=limits.nodes&&variables_<static_cast<std::size_t>(std::numeric_limits<fp::Literal>::max()),"DPLL dimensions");
        for(auto& c:clauses_)c=fp::canonical_clause(std::move(c),variables_,budget_);
    }
    std::optional<fp::CNF> prove(){fp::require(!used_,"DPLL session already consumed");used_=true;fp::Clause decisions;if(!refute(decisions,0))return {};return additions_;}
};

// Keep the single-use refutation API and its distinction between an absent
// proof (SAT) and failures (exceptions). SMT and GroundResolution reuse it.
class DPLL {
    sat::Solver solver_;
public:
    DPLL(fp::CNF clauses, std::size_t variables, fp::Limits limits)
        : solver_(std::move(clauses), variables, limits) {}

    std::optional<fp::CNF> prove() { return sat::detail::refutation(solver_.solve()); }
};

inline fp::Tactic dpll() {
    return [](const fp::Theory& t,const fp::Judgment& j,const fp::Policy& p,fp::Limits l)->std::optional<fp::Certificate>{
        if(t.logic()!=fp::Logic::ClassicalHOL||!p.allow_classical)return {};
        fp::Budget b(l);t.validate(j,b);auto e=fp::encode_refutation(j,b);
        auto proof=sat::refute(e.clauses,e.variables.size(),b);if(!proof)return {};
        auto c=fp::certificate(t,{{fp::Rule::RUP,{},fp::certificate_terms(j),{},std::move(*proof)}},0,j,l);
        if(!fp::Kernel().check(t,c,p,l))return {};
        return c;
    };
}
}
