#ifndef FIRESTONE_LIBSYNTH_SYMBOLIC_REFINEMENT_HPP
#define FIRESTONE_LIBSYNTH_SYMBOLIC_REFINEMENT_HPP

#include "RefinementCalc.hpp"
#include <initializer_list>

namespace libstone::firestone::synth {

enum class SmtStatus { Sat, Unsat, Unknown };

struct SymbolicQueries {
    std::string violations;
    std::string undefined_predicates; // Empty if neither predicate is present.
};

namespace detail {
struct SmtTerm {
    std::string value;
    std::string defined;
};

inline std::string smt_call(std::string_view op, std::initializer_list<std::string_view> args) {
    std::string result{"("};
    result += op;
    for (auto arg : args) {
        result += ' ';
        result += arg;
    }
    return result + ')';
}

class RefinementSmtWriter {
    std::string script_ = "(set-logic QF_BV)\n";
    std::size_t next_ = 0;

    static std::string_view sort_text(Sort sort) {
        return sort == Sort::Int ? "(_ BitVec 64)" : "Bool";
    }
    std::string bind(Sort sort, const std::string& expression) {
        auto name = std::string("t") + std::to_string(next_++);
        script_ += "(define-fun " + name + " () ";
        script_ += sort_text(sort);
        script_ += " " + expression + ")\n";
        return name;
    }

public:
    std::vector<SmtTerm> inputs;

    explicit RefinementSmtWriter(const Signature& signature) {
        for (auto sort : signature) {
            auto name = std::string("x") + std::to_string(inputs.size());
            script_ += "(declare-fun " + name + " () ";
            script_ += sort_text(sort);
            script_ += ")\n";
            inputs.push_back({std::move(name), "true"});
        }
    }

    SmtTerm encode(const Term& root) {
        // A fresh cache per expression: the postcondition has an extra input.
        std::unordered_map<const Expr*, SmtTerm> memo;
        auto visit = [&](auto&& recurse, const Term& t) -> SmtTerm {
            const auto op = t->op();
            if (op == Op::Input) return inputs[t->input_index()];
            if (op == Op::Constant) {
                if (t->sort() == Sort::Bool) return {value_text(t->value()), "true"};
                const auto bits = static_cast<std::uint64_t>(std::get<std::int64_t>(t->value()));
                return {"(_ bv" + std::to_string(bits) + " 64)", "true"};
            }
            if (auto found = memo.find(t.get()); found != memo.end()) return found->second;

            const auto& args = t->args();
            const auto a = recurse(recurse, args[0]);
            std::string value, defined;
            if (op == Op::Not) {
                value = smt_call("not", {a.value});
                defined = a.defined;
            } else {
                const auto b = recurse(recurse, args[1]);
                defined = smt_call("and", {a.defined, b.defined});
                switch (op) {
                case Op::Ite: {
                    const auto c = recurse(recurse, args[2]);
                    value = smt_call("ite", {a.value, b.value, c.value});
                    defined = smt_call("and", {a.defined,
                                               smt_call("ite", {a.value, b.defined, c.defined})});
                    break;
                }
                case Op::And:
                case Op::Or: {
                    value = smt_call(spelling(op), {a.value, b.value});
                    const auto skip = op == Op::And ? smt_call("not", {a.value}) : a.value;
                    defined = smt_call("and", {a.defined, smt_call("or", {skip, b.defined})});
                    break;
                }
                case Op::Eq: value = smt_call("=", {a.value, b.value}); break;
                case Op::Lt: value = smt_call("bvslt", {a.value, b.value}); break;
                case Op::Le: value = smt_call("bvsle", {a.value, b.value}); break;
                case Op::Add:
                case Op::Sub:
                case Op::Mul: {
                    const std::string_view operation =
                        op == Op::Add ? "bvadd" : op == Op::Sub ? "bvsub" : "bvmul";
                    const std::string_view extend = op == Op::Mul ? "(_ sign_extend 64)"
                                                                  : "(_ sign_extend 1)";
                    const auto wide = smt_call(operation, {smt_call(extend, {a.value}),
                                                           smt_call(extend, {b.value})});
                    value = bind(Sort::Int, smt_call("(_ extract 63 0)", {wide}));
                    const auto fits = smt_call("=", {wide, smt_call(extend, {value})});
                    defined = smt_call("and", {defined, fits});
                    break;
                }
                default: throw std::logic_error("unexpected LibSynth expression operator");
                }
            }
            if (op != Op::Add && op != Op::Sub && op != Op::Mul) value = bind(t->sort(), value);
            auto encoded = SmtTerm{std::move(value), bind(Sort::Bool, defined)};
            return memo.emplace(t.get(), std::move(encoded)).first->second;
        };
        return visit(visit, root);
    }

    std::string query(std::string_view assertion) const {
        return script_ + smt_call("assert", {assertion}) + "\n(check-sat)\n";
    }
};

inline SymbolicQueries refinement_queries(const Contract& contract, const Term& candidate) {
    RefinementSmtWriter writer(contract.inputs);
    const SmtTerm truth{"true", "true"};
    const auto pre = contract.requires_term ? writer.encode(contract.requires_term) : truth;
    const auto result = writer.encode(candidate);
    writer.inputs.push_back(result);
    const auto post = contract.ensures_term ? writer.encode(contract.ensures_term) : truth;
    const auto applicable = smt_call("and", {pre.defined, pre.value});
    const auto result_defined = smt_call("and", {applicable, result.defined});
    const auto failed_result = smt_call("and", {applicable, smt_call("not", {result.defined})});
    const auto failed_post = smt_call("and", {result_defined, post.defined,
                                             smt_call("not", {post.value})});
    const auto violation = smt_call("or", {failed_result, failed_post});
    SymbolicQueries out{writer.query(violation), {}};
    if (contract.requires_term || contract.ensures_term) {
        const auto undefined = smt_call("or", {smt_call("not", {pre.defined}),
                                              smt_call("and", {result_defined,
                                                               smt_call("not", {post.defined})})});
        out.undefined_predicates = writer.query(undefined);
    }
    return out;
}

template<class Solver>
Verification solve_refinement(const SymbolicQueries& queries, Solver& solver) {
    switch (solver(std::string_view(queries.violations))) {
    case SmtStatus::Sat: return Verification::Counterexample;
    case SmtStatus::Unknown: return Verification::Unknown;
    case SmtStatus::Unsat: break;
    default: throw std::invalid_argument("invalid SMT solver status");
    }
    if (queries.undefined_predicates.empty()) return Verification::Valid;
    switch (solver(std::string_view(queries.undefined_predicates))) {
    case SmtStatus::Unsat: return Verification::Valid;
    case SmtStatus::Sat:
    case SmtStatus::Unknown: return Verification::Unknown;
    }
    throw std::invalid_argument("invalid SMT solver status");
}
} // namespace detail

// Each query is a self-contained SMT-LIB script. A model for the first query
// is a counterexample; a model for the second reaches an undefined predicate.
inline SymbolicQueries export_refinement_smt(const Contract& contract, const Term& candidate) {
    (void)validate_contract(contract);
    if (!candidate || candidate->sort() != contract.output || !well_typed(candidate, contract.inputs))
        throw std::invalid_argument("invalid contract candidate");
    return detail::refinement_queries(contract, candidate);
}

template<class Solver>
Verification verify_symbolic_refinement(const Contract& contract, const Term& candidate,
                                         Solver&& solver) {
    return detail::solve_refinement(export_refinement_smt(contract, candidate), solver);
}

template<class Solver>
SearchResult synthesize_symbolic_refinement(const Grammar& grammar, HoleId root,
                                             const Contract& contract, Solver&& solver,
                                             SearchBudget budget = {},
                                             Strategy strategy = Strategy::BottomUp) {
    detail::validate_refinement_grammar(grammar, root, contract);
    return detail::search_refinement(grammar, root, budget, strategy, [&](const Term& term) {
        return detail::solve_refinement(detail::refinement_queries(contract, term), solver);
    });
}

} // namespace libstone::firestone::synth
#endif
