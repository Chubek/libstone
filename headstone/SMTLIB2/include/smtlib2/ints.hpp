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
/// @implstring Bounded conjunction-only QF_LIA adapter. Each integer variable
/// must have syntactically derivable inclusive lower and upper bounds from
/// unit-coefficient constraints. Nonconjunctive Boolean operators are validated
/// but incomplete, unsupported arithmetic is rejected, and incomplete bounds
/// or disequality searches are not conflicts. The enumeration certificate proves only the extracted box
/// and constraints; the source-to-problem translation must also be trusted.
/// The plugin accepts positive conjunction literals only; negative assignments
/// are incomplete. Its conflict clause negates the complete assigned trail.
inline constexpr LogicCapabilities lia_logic_capabilities{
    "QF_LIA", true, false, true, false, true, false, false, false};

namespace ints {
using Environment = std::set<std::string>;
struct Affine { std::vector<Integer> coefficients; Integer constant = 0; };
struct Problem {
    LiaProblem box;
    std::vector<std::string> names;
    bool complete = true;
    std::vector<std::vector<Affine>> distinct;
    bool contradictory_bounds = false;
    bool budget_exhausted = false;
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
    if (e.is_list || e.kind != TokenKind::atom) return {};
    return e.atom;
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
inline void formula(const SExpr& e, Problem& p) {
    if (!e.is_list) {
        if (op(e) == "true") return;
        if (op(e) == "false") { p.box.constraints.push_back({std::vector<Integer>(p.names.size(), 0), 1, LiaRelation::eq}); return; }
        throw Error(e.span, "expected arithmetic comparison", ErrorCategory::semantic);
    }
    if (e.children.empty()) throw Error(e.span, "empty Boolean application", ErrorCategory::syntax);
    const auto name = op(e.children[0]);
    if (name == "and") {
        if (e.children.size() < 3) throw Error(e.span, "and requires at least two operands", ErrorCategory::semantic);
        for (std::size_t i = 1; i < e.children.size(); ++i) formula(e.children[i], p);
        return;
    }
    if (name == "or" || name == "not" || name == "xor" || name == "=>" || name == "ite") {
        if ((name == "not" && e.children.size() != 2) ||
            (name == "ite" && e.children.size() != 4) ||
            ((name == "or" || name == "xor" || name == "=>") && e.children.size() < 3))
            throw Error(e.span, "invalid Boolean operator arity", ErrorCategory::semantic);
        for (std::size_t i = 1; i < e.children.size(); ++i) {
            Problem branch;
            branch.names = p.names;
            formula(e.children[i], branch);
        }
        p.complete = false;
        return;
    }
    if (name != "=" && name != "distinct" && name != "<=" && name != "<" && name != ">=" && name != ">")
        throw Error(e.span, "unsupported QF_LIA Boolean operator: " + name, ErrorCategory::unsupported);
    if (e.children.size() < 3) throw Error(e.span, "comparison requires at least two operands", ErrorCategory::semantic);
    std::vector<Affine> args;
    for (std::size_t i = 1; i < e.children.size(); ++i) args.push_back(expression(e.children[i], p.names));
    if (name == "distinct") { p.distinct.push_back(std::move(args)); return; }
    for (std::size_t i = 1; i < args.size(); ++i) {
        const auto relation = name == "=" ? LiaRelation::eq :
            (name == "<=" || name == "<") ? LiaRelation::le : LiaRelation::ge;
        p.box.constraints.push_back(compare(args[i-1], args[i], relation,
                                             name == "<" ? 1 : name == ">" ? -1 : 0));
    }
}
inline Problem translate(const Environment& env, const std::vector<SExpr>& formulas,
                         std::size_t max_work = 10000000) {
    Problem p;
    p.names.assign(env.begin(), env.end());
    for (const auto& f : formulas) {
        const auto cost = structural_cost(f, max_work, p.names.size());
        if (!max_work || cost >= max_work) { p.complete = false; p.budget_exhausted = true; return p; }
        max_work -= cost;
        formula(f, p);
    }
    std::vector<std::optional<Integer>> lower(p.names.size()), upper(p.names.size());
    for (const auto& c : p.box.constraints) {
        std::size_t index = p.names.size();
        for (std::size_t i = 0; i < p.names.size(); ++i) if (c.coefficients[i] != 0) {
            if (index != p.names.size()) { index = p.names.size(); break; }
            index = i;
        }
        if (index == p.names.size()) continue;
        const auto a = c.coefficients[index];
        if (a != 1 && a != -1) continue;
        const Integer bound = a == 1 ? -c.constant : c.constant;
        const bool is_lower = (c.relation == LiaRelation::ge) == (a == 1);
        auto update_lower = [&] { if (!lower[index] || *lower[index] < bound) lower[index] = bound; };
        auto update_upper = [&] { if (!upper[index] || bound < *upper[index]) upper[index] = bound; };
        if (c.relation == LiaRelation::eq) { update_lower(); update_upper(); }
        else if (is_lower) update_lower(); else update_upper();
    }
    for (std::size_t i = 0; i < p.names.size(); ++i) {
        if (!lower[i] || !upper[i]) { p.complete = false; p.box.bounds.push_back({0, 0}); }
        else if (*upper[i] < *lower[i]) {
            // Every possible integer violates at least one of the original
            // unit bounds. Enumeration checks a representative; the extracted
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
        if (result_.status == CheckResult::sat && check_lia_model(problem_.box, result_.model, budget_)) {
            auto distinct_budget = budget_;
            // A candidate is sound if it satisfies every distinct group. A
            // failed candidate is incomplete rather than an unsound UNSAT.
            for (const auto& group : problem_.distinct) {
                std::vector<Integer> values;
                for (const auto& a : group) {
                    if (!charge(distinct_budget, result_.model.size() + values.size() + 1)) return TheoryCheck::incomplete;
                    Integer value = a.constant;
                    for (std::size_t i = 0; i < result_.model.size(); ++i)
                        value += a.coefficients[i] * result_.model[i];
                    for (const auto& prior : values) if (prior == value) return TheoryCheck::incomplete;
                    values.push_back(std::move(value));
                }
            }
            return TheoryCheck::consistent;
        }
        if (result_.status == CheckResult::unsat && check_lia_certificate(problem_.box, result_.certificate, budget_)) {
            explanation.push_back(-1); return TheoryCheck::conflict;
        }
        result_ = {}; return TheoryCheck::incomplete;
    }
    bool construct_model() override {
        if (result_.status != CheckResult::sat || !check_lia_model(problem_.box, result_.model, budget_)) return false;
        auto distinct_budget = budget_;
        for (const auto& group : problem_.distinct) {
            std::vector<Integer> values;
            for (const auto& a : group) {
                if (!charge(distinct_budget, result_.model.size() + values.size() + 1)) return false;
                Integer value = a.constant;
                for (std::size_t i = 0; i < result_.model.size(); ++i)
                    value += a.coefficients[i] * result_.model[i];
                for (const auto& prior : values) if (prior == value) return false;
                values.push_back(std::move(value));
            }
        }
        return true;
    }
    const LiaResult& result() const noexcept { return result_; }
    const Problem& problem() const noexcept { return problem_; }
private:
    Problem problem_; std::size_t budget_; std::vector<int> trail_; LiaResult result_;
};
} // namespace ints
} // namespace smtlib2
