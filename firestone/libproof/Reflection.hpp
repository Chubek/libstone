#pragma once
#include "Normalization.hpp"
namespace Firestone::proof {
using Values = std::map<Term,Integer>;
inline Integer checked_integer(Integer value, Budget& budget) {
    bounded(value.bit_length() <= budget.limits().bits, "arithmetic bit budget"); return value;
}
inline Integer bit_mod(Integer x, std::size_t width) { return x % (Integer(1) << width); }
// The evaluator's domain is explicit: Bool, Int, Nat, and finite bitvectors;
// unsupported constants, binders and higher-order applications are not guessed.
inline Integer evaluate(const Term& t, const Values& env, Budget& budget) {
    budget.tick();
    const auto kind = t.type().kind();
    if (t.op() == Op::Free || t.op() == Op::Constant) {
        auto i = env.find(t);
        if (i == env.end()) throw Error("unassigned reflective atom", Status::Unknown);
        const auto& v = i->second;
        require(kind == Sort::Bool || numeric(kind), "unsupported value sort");
        require(kind != Sort::Bool || (v == Integer(0) || v == Integer(1)), "invalid boolean value");
        require(kind != Sort::Nat || v.sign() >= 0, "invalid natural value");
        require(kind != Sort::BitVector || (v.sign() >= 0 && v.bit_length() <= t.type().width()), "invalid bitvector value");
        return checked_integer(v,budget);
    }
    if (t.op() == Op::True) return Integer(1);
    if (t.op() == Op::False) return Integer(0);
    if (t.op() == Op::Number) return checked_integer(Integer(t.symbol()),budget);
    if (is_binder(t.op()) || t.op() == Op::Apply || t.op() == Op::Bound)
        throw Error("unsupported reflective term",Status::Unknown);
    const auto& a = t.args();
    auto x = evaluate(a[0],env,budget);
    Integer y;
    if (a.size() == 2) y = evaluate(a[1],env,budget);
    auto result = Integer(0);
    switch (t.op()) {
    case Op::Imp: return Integer(x.is_zero() || !y.is_zero());
    case Op::And: return Integer(!x.is_zero() && !y.is_zero());
    case Op::Or: return Integer(!x.is_zero() || !y.is_zero());
    case Op::Not: return Integer(x.is_zero());
    case Op::Equal: return Integer(x == y);
    case Op::Le: case Op::BvUle: return Integer(x <= y);
    case Op::Lt: case Op::BvUlt: return Integer(x < y);
    case Op::Add: result = x + y; break;
    case Op::Sub: result = x - y; break;
    case Op::Mul:
        budget.tick(1 + x.bit_length() / 16 * (1 + y.bit_length() / 16));
        result = x * y; break;
    case Op::Neg: result = -x; break;
    case Op::Succ: result = x + Integer(1); break;
    case Op::BvShl: case Op::BvLShr:
        if (y >= Integer(static_cast<std::int64_t>(t.type().width()))) return Integer(0);
        result = t.op() == Op::BvShl ? x << static_cast<std::size_t>(y.to_int64()) : x >> static_cast<std::size_t>(y.to_int64());
        break;
    case Op::BvAnd: case Op::BvOr: case Op::BvXor: case Op::BvNot:
        for (std::size_t i = 0; i < t.type().width(); ++i) {
            budget.tick();
            bool p=x.test_bit(i), q=y.test_bit(i);
            bool v = t.op()==Op::BvAnd ? p && q : t.op()==Op::BvOr ? p || q : t.op()==Op::BvXor ? p != q : !p;
            if (v) result += Integer(1) << i;
        }
        break;
    default: throw Error("unsupported reflective operator",Status::Unknown);
    }
    if (kind == Sort::BitVector) result = bit_mod(result,t.type().width());
    return checked_integer(std::move(result),budget);
}
inline void finite_atoms(const Term& t, std::set<Term>& atoms, Budget& budget) {
    budget.tick();
    if (t.op() == Op::Free || t.op() == Op::Constant) {
        if(t.type().kind()!=Sort::Bool&&t.type().kind()!=Sort::BitVector)throw Error("nonfinite reflective variable",Status::Unknown);
        atoms.insert(t);
    }
    for (const auto& a : t.args()) finite_atoms(a,atoms,budget);
}
struct FiniteResult { Status status; Values witness; std::size_t checked; };
inline FiniteResult finite_decide(const Theory& theory, const Judgment& judgment, Budget& budget) {
    require(theory.logic() == Logic::ClassicalHOL, "reflection requires classical foundation");
    theory.validate(judgment,budget);
    Judgment j{{},normalize(theory,judgment.conclusion,budget)};
    for (const auto& a : judgment.assumptions) j.assumptions.insert(normalize(theory,a,budget));
    std::set<Term> atoms;
    for (const auto& a : j.assumptions) finite_atoms(a,atoms,budget);
    finite_atoms(j.conclusion,atoms,budget);
    std::size_t total=1;
    std::vector<std::pair<Term,std::size_t>> domains;
    for (const auto& a : atoms) {
        auto w=a.type().kind()==Sort::Bool ? 1 : a.type().width();
        bounded(w < std::numeric_limits<std::size_t>::digits, "finite assignment width limit");
        std::size_t count=std::size_t(1)<<w;
        bounded(total <= budget.limits().assignments/count, "finite assignment budget");
        total*=count; domains.emplace_back(a,count);
    }
    bounded(total <= budget.limits().assignments, "finite assignment budget");
    for (std::size_t n=0;n<total;++n) {
        budget.tick();
        Values env; auto index=n;
        for (const auto& d : domains) {
            // width <= 63 and enumeration budget prechecked
            env.emplace(d.first,Integer(static_cast<std::int64_t>(index%d.second))); index/=d.second;
        }
        bool active=true;
        for (const auto& a : j.assumptions) if (evaluate(a,env,budget).is_zero()) {active=false;break;}
        if (active && evaluate(j.conclusion,env,budget).is_zero()) return {theory.axioms().empty()?Status::Counterexample:Status::Unknown,std::move(env),n+1};
    }
    return {Status::Checked,{},total};
}
}
