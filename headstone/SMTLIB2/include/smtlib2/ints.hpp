#pragma once
#include "elaboration.hpp"
#include "lia_solver.hpp"
#include "logic.hpp"
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace smtlib2 {
/// @implstring Conjunction-only QF_LIA adapter. A finite box is inferred from
/// single-variable affine comparisons. For unbounded dimensions the solver
/// tries one candidate coordinate; a failed guess does not prove UNSAT.
/// Negation is pushed through `not`, `or`, and binary comparisons where this
/// yields a conjunction. Remaining nonconjunctive formulas are validated but
/// incomplete, and unsupported arithmetic is rejected. Integer `distinct`
/// expands to pairwise disequalities, included in witness and
/// certificate checking. The enumeration certificate proves only the extracted
/// box and constraints; the source-to-problem translation must also be trusted.
/// The plugin accepts positive conjunction literals only; negative assignments
/// are incomplete. Its conflict clause negates the complete assigned trail.
inline constexpr LogicCapabilities lia_logic_capabilities{
    "QF_LIA", true, false, true, false, true, false, false, false};

namespace ints {
using Environment = std::set<std::string>;
inline bool builtin(std::string_view name) {
    if (is_bool_builtin(name)) return true;
    for (auto op : {"+", "-", "*", "div", "mod", "abs", "<", ">", "<=", ">="})
        if (name == op) return true;
    return false;
}
struct Affine { std::vector<Integer> coefficients; Integer constant = 0; };
struct Problem {
    LiaProblem box;
    std::vector<std::string> names;
    bool complete = true;
    bool contradictory_bounds = false;
    bool budget_exhausted = false;
    bool guessed_bounds = false;
};

inline bool charge(std::size_t& work, std::size_t amount) {
    if (amount > work) { work = 0; return false; }
    work -= amount; return true;
}
inline std::size_t structural_cost(const SExpr& root, std::size_t budget, std::size_t variables) {
    std::vector<const SExpr*> pending{&root};
    const auto initial = budget;
    while (!pending.empty()) {
        const auto* node = pending.back(); pending.pop_back();
        if (!charge(budget, variables + 1)) return initial;
        if (node->is_list) for (const auto& child : node->children) pending.push_back(&child);
    }
    return initial - budget;
}
inline std::string symbol(const SExpr& e) {
    return std::string(bool_elaboration::symbol_view(e, e.span));
}
inline std::string op(const SExpr& e) {
    if (e.is_list || (e.kind != TokenKind::atom && e.kind != TokenKind::quoted_symbol)) return {};
    return symbol(e);
}
inline bool integer_literal(const SExpr& e) {
    if (!e.is_list) return e.kind == TokenKind::numeral;
    return e.children.size() == 2 && op(e.children[0]) == "-" &&
           !e.children[1].is_list && e.children[1].kind == TokenKind::numeral;
}
inline Affine expression(const SExpr& e, const std::vector<std::string>& names) {
    Affine out{std::vector<Integer>(names.size(), Integer(0)), 0};
    if (!e.is_list) {
        if (e.kind == TokenKind::numeral) { out.constant = parse_numeral(e.atom); return out; }
        if (e.kind != TokenKind::atom && e.kind != TokenKind::quoted_symbol)
            throw Error(e.span, "expected integer term", ErrorCategory::semantic);
        const auto key = symbol(e);
        for (std::size_t i = 0; i < names.size(); ++i)
            if (names[i] == key) { out.coefficients[i] = 1; return out; }
        throw Error(e.span, "undeclared integer symbol: " + key, ErrorCategory::semantic);
    }
    if (e.children.empty()) throw Error(e.span, "empty integer application", ErrorCategory::syntax);
    const auto name = op(e.children[0]);
    if (name == "*" && e.children.size() == 3) {
        const auto& left = e.children[1];
        const auto& right = e.children[2];
        const bool left_literal = integer_literal(left);
        const auto& literal = left_literal ? left : right;
        const auto& operand = left_literal ? right : left;
        if (integer_literal(literal)) {
            const auto factor = expression(literal, names).constant;
            out = expression(operand, names);
            for (auto& coefficient : out.coefficients) coefficient *= factor;
            out.constant *= factor;
            return out;
        }
    }
    if (name != "+" && name != "-")
        throw Error(e.span, "unsupported integer operator: " + name, ErrorCategory::unsupported);
    if (e.children.size() < 2 || (name == "+" && e.children.size() < 3))
        throw Error(e.span, "invalid integer operator arity", ErrorCategory::semantic);
    for (std::size_t i = 1; i < e.children.size(); ++i) {
        auto arg = expression(e.children[i], names);
        const bool negate = name == "-" && (i > 1 || e.children.size() == 2);
        out.constant += negate ? -arg.constant : arg.constant;
        for (std::size_t j = 0; j < names.size(); ++j)
            out.coefficients[j] += negate ? -arg.coefficients[j] : arg.coefficients[j];
    }
    return out;
}
inline LiaConstraint compare(const Affine& a, const Affine& b, LiaRelation relation, int shift = 0) {
    LiaConstraint c{a.coefficients, a.constant - b.constant + shift, relation};
    for (std::size_t i = 0; i < c.coefficients.size(); ++i) c.coefficients[i] -= b.coefficients[i];
    return c;
}
inline bool formula(const SExpr& e, Problem& p, std::size_t& work, bool negated = false) {
    if (!e.is_list) {
        const auto name = op(e);
        if (name == "true" || name == "false") {
            if ((name == "true") == negated)
                p.box.constraints.push_back({std::vector<Integer>(p.names.size(), 0), 1, LiaRelation::eq});
            return true;
        }
        throw Error(e.span, "expected arithmetic comparison", ErrorCategory::semantic);
    }
    if (e.children.empty()) throw Error(e.span, "empty Boolean application", ErrorCategory::syntax);
    auto name = op(e.children[0]);
    if (name == "not") {
        if (e.children.size() != 2)
            throw Error(e.span, "not requires one operand", ErrorCategory::semantic);
        return formula(e.children[1], p, work, !negated);
    }
    if ((name == "and" && !negated) || (name == "or" && negated)) {
        if (e.children.size() < 3)
            throw Error(e.span, name + " requires at least two operands", ErrorCategory::semantic);
        for (std::size_t i = 1; i < e.children.size(); ++i)
            if (!formula(e.children[i], p, work, negated)) return false;
        return true;
    }
    if (name == "or" || name == "and" || name == "xor" || name == "=>" || name == "ite") {
        if (name == "ite" ? e.children.size() != 4 : e.children.size() < 3)
            throw Error(e.span, "invalid Boolean operator arity", ErrorCategory::semantic);
        for (std::size_t i = 1; i < e.children.size(); ++i) {
            Problem branch;
            branch.names = p.names;
            if (!formula(e.children[i], branch, work)) return false;
        }
        p.complete = false;
        return true;
    }
    if (name != "=" && name != "distinct" && name != "<=" && name != "<" && name != ">=" && name != ">")
        throw Error(e.span, "unsupported QF_LIA Boolean operator: " + name, ErrorCategory::unsupported);
    if (e.children.size() < 3) throw Error(e.span, "comparison requires at least two operands", ErrorCategory::semantic);
    std::vector<Affine> args;
    for (std::size_t i = 1; i < e.children.size(); ++i) args.push_back(expression(e.children[i], p.names));
    if (negated) {
        if (args.size() != 2) {
            p.complete = false;
            return true;
        }
        if (name == "=") name = "distinct";
        else if (name == "distinct") name = "=";
        else if (name == "<=") name = ">";
        else if (name == "<") name = ">=";
        else if (name == ">=") name = "<";
        else name = "<=";
    }
    if (name == "distinct") {
        for (std::size_t i = 1; i < args.size(); ++i)
            for (std::size_t j = 0; j < i; ++j) {
                if (!charge(work, p.names.size() + 1)) return false;
                p.box.constraints.push_back(compare(args[j], args[i], LiaRelation::ne));
            }
        return true;
    }
    for (std::size_t i = 1; i < args.size(); ++i) {
        const auto relation = name == "=" ? LiaRelation::eq :
            (name == "<=" || name == "<") ? LiaRelation::le : LiaRelation::ge;
        p.box.constraints.push_back(compare(args[i-1], args[i], relation,
                                             name == "<" ? 1 : name == ">" ? -1 : 0));
    }
    return true;
}
inline Problem translate(const Environment& env, const std::vector<SExpr>& formulas,
                         std::size_t max_work = 10000000) {
    Problem p;
    p.names.assign(env.begin(), env.end());
    for (const auto& f : formulas) {
        const auto cost = structural_cost(f, max_work, p.names.size());
        if (!max_work || cost >= max_work) { p.complete = false; p.budget_exhausted = true; return p; }
        max_work -= cost;
        if (!formula(f, p, max_work)) {
            p.complete = false;
            p.budget_exhausted = true;
            return p;
        }
    }
    std::vector<std::optional<Integer>> lower(p.names.size()), upper(p.names.size());
    std::vector<bool> referenced(p.names.size());
    for (const auto& c : p.box.constraints) {
        std::size_t index = p.names.size();
        bool single_variable = true;
        for (std::size_t i = 0; i < p.names.size(); ++i) if (c.coefficients[i] != 0) {
            referenced[i] = true;
            if (index != p.names.size()) single_variable = false;
            index = i;
        }
        if (!single_variable || index == p.names.size() || c.relation == LiaRelation::ne) continue;
        const auto& coefficient = c.coefficients[index];
        const bool negative = coefficient.negative();
        auto [floor, remainder] = negative ? divmod(c.constant, -coefficient)
                                           : divmod(-c.constant, coefficient);
        const Integer ceil = remainder == 0 ? floor : floor + 1;
        if (c.relation == LiaRelation::eq || (c.relation == LiaRelation::ge) != negative)
            if (!lower[index] || *lower[index] < ceil) lower[index] = ceil;
        if (c.relation == LiaRelation::eq || (c.relation == LiaRelation::le) != negative)
            if (!upper[index] || floor < *upper[index]) upper[index] = floor;
    }
    for (std::size_t i = 0; i < p.names.size(); ++i) {
        if (!referenced[i]) {
            p.box.bounds.push_back({0, 0});
        } else if (!lower[i] || !upper[i]) {
            p.guessed_bounds = true;
            Integer candidate = 0;
            if (lower[i] && *lower[i] > 0) candidate = *lower[i];
            if (upper[i] && *upper[i] < 0) candidate = *upper[i];
            p.box.bounds.push_back({candidate, candidate});
        } else if (*upper[i] < *lower[i]) {
            // Every possible integer violates at least one of the original
            // bounds. Enumeration checks a representative; the extracted
            // contradictory bounds justify its extension outside the box.
            p.contradictory_bounds = true;
            p.box.bounds.push_back({*lower[i], *lower[i]});
        } else p.box.bounds.push_back({*lower[i], *upper[i]});
    }
    return p;
}

class Plugin final : public BooleanTheoryPlugin {
public:
    Plugin(Problem problem, std::size_t budget) : problem_(std::move(problem)), budget_(budget) {}
    void assign(int literal, std::size_t) override { trail_.push_back(literal); }
    void backtrack(std::size_t size) override { if (size <= trail_.size()) trail_.resize(size); result_ = {}; }
    TheoryCheck check(std::vector<int>& explanation) override {
        explanation.clear(); result_ = {};
        if (!problem_.complete || trail_.size() != 1 || trail_[0] != 1)
            return TheoryCheck::incomplete;
        result_ = solve_lia(problem_.box, budget_);
        if (construct_model())
            return TheoryCheck::consistent;
        if (result_.status == CheckResult::unsat &&
            (!problem_.guessed_bounds || problem_.contradictory_bounds) &&
            check_lia_certificate(problem_.box, result_.certificate, budget_)) {
            explanation.push_back(-1); return TheoryCheck::conflict;
        }
        result_ = {}; return TheoryCheck::incomplete;
    }
    bool construct_model() override {
        return result_.status == CheckResult::sat &&
               check_lia_model(problem_.box, result_.model, budget_);
    }
    const LiaResult& result() const noexcept { return result_; }
    const Problem& problem() const noexcept { return problem_; }
private:
    Problem problem_; std::size_t budget_; std::vector<int> trail_; LiaResult result_;
};
} // namespace ints
} // namespace smtlib2
