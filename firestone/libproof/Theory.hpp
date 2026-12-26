#pragma once
#include "Judgment.hpp"

namespace Firestone::proof {
enum class Logic { IntuitionisticHOL, ClassicalHOL };
class Theory {
    Logic logic_;
    std::set<std::string> sorts_;
    std::map<std::string,Type> constants_;
    std::map<std::string,Term> definitions_, axioms_;
    void closed(const Term& t, Budget& budget) const {
        validate(t, budget); std::set<Term> free; collect_free(t, free, budget);
        require(free.empty(), "theory declaration has free variables");
    }
public:
    explicit Theory(Logic logic = Logic::ClassicalHOL) : logic_(logic) {
        require(logic == Logic::ClassicalHOL || logic == Logic::IntuitionisticHOL, "unknown foundation");
    }
    Logic logic() const noexcept { return logic_; }
    const auto& sorts() const noexcept { return sorts_; }
    const auto& constants() const noexcept { return constants_; }
    const auto& definitions() const noexcept { return definitions_; }
    const auto& axioms() const noexcept { return axioms_; }
    void validate_type(const Type& type, Budget& budget) const {
        budget.tick(); budget.depth(type.depth());
        bounded(type.key().size() <= budget.limits().bytes, "type byte limit");
        if (type.kind() == Sort::Named) require(sorts_.count(type.name()) != 0, "undeclared sort");
        if (type.kind() == Sort::BitVector) bounded(type.width() <= budget.limits().bits, "bitvector width budget");
        for (const auto& t : type.children()) validate_type(t, budget);
    }
    void validate_at(const Term& t, std::vector<Type>& scopes, Budget& budget) const {
        budget.tick(); budget.depth(t.depth());
        bounded(t.key().size() <= budget.limits().bytes, "term byte limit");
        validate_type(t.type(), budget);
        if (t.op() == Op::Bound) {
            require(t.index() < scopes.size() && scopes[scopes.size()-1-t.index()] == t.type(), "ill-scoped bound variable");
        } else if (t.op() == Op::Constant) {
            auto i = constants_.find(t.symbol());
            require(i != constants_.end() && i->second == t.type(), "undeclared or mistyped constant");
        } else if (t.op() == Op::Number) {
            bounded(Integer(t.symbol()).bit_length() <= budget.limits().bits, "literal bit budget");
        }
        if (is_binder(t.op())) {
            validate_type(t.binder_type(), budget);
            scopes.push_back(t.binder_type());
        }
        for (const auto& a : t.args()) validate_at(a, scopes, budget);
        if (is_binder(t.op())) scopes.pop_back();
    }
    void validate(const Term& t, Budget& budget) const {
        std::vector<Type> scope; validate_at(t, scope, budget);
    }
    void proposition(const Term& t, Budget& budget) const {
        require(t.type() == Type::boolean(), "judgment must be boolean"); validate(t, budget);
    }
    void validate(const Judgment& j, Budget& budget) const {
        bounded(j.assumptions.size() <= budget.limits().nodes, "assumption limit");
        for (const auto& a : j.assumptions) proposition(a, budget);
        proposition(j.conclusion, budget);
    }
    Theory with_sort(std::string name) const {
        check_name(name); require(!sorts_.count(name), "duplicate sort");
        Theory next = *this; next.sorts_.insert(std::move(name)); return next;
    }
    Theory with_constant(std::string name, Type t, Limits limits = {}) const {
        check_name(name); require(!constants_.count(name), "duplicate constant");
        Budget b(limits); validate_type(t,b);
        Theory next = *this; next.constants_.emplace(std::move(name), std::move(t)); return next;
    }
    Theory with_definition(std::string name, Term rhs, Limits limits = {}) const {
        check_name(name); require(!constants_.count(name), "duplicate constant/definition");
        Budget b(limits); closed(rhs,b); // Validate against the OLD signature: no recursion or forward references.
        Theory next = with_constant(name, rhs.type(), limits);
        next.definitions_.emplace(std::move(name), std::move(rhs)); return next;
    }
    Theory with_axiom(std::string name, Term proposition, Limits limits = {}) const {
        check_name(name); require(!axioms_.count(name), "duplicate axiom");
        require(proposition.type() == Type::boolean(), "axiom must be a proposition");
        Budget b(limits); closed(proposition,b);
        Theory next = *this; next.axioms_.emplace(std::move(name), std::move(proposition)); return next;
    }
    // Collision-free structural identity; a hash may index this, but cannot replace equality.
    std::string identity(Limits limits = {}) const {
        std::string out = logic_ == Logic::ClassicalHOL ? "Firestone.HOL.classical.1;" : "Firestone.HOL.intuitionistic.1;";
        auto append = [&](const std::string& value) {
            bounded(value.size() <= limits.bytes && out.size() <= limits.bytes - value.size(), "theory identity byte limit");
            field(out, value); bounded(out.size() <= limits.bytes, "theory identity byte limit");
        };
        append(std::to_string(sorts_.size()));
        for (const auto& s : sorts_) append(s);
        append(std::to_string(constants_.size()));
        for (const auto& entry : constants_) { append(entry.first); append(entry.second.key()); }
        append(std::to_string(definitions_.size()));
        for (const auto& entry : definitions_) { append(entry.first); append(entry.second.key()); }
        append(std::to_string(axioms_.size()));
        for (const auto& entry : axioms_) { append(entry.first); append(entry.second.key()); }
        return out;
    }
};
}
