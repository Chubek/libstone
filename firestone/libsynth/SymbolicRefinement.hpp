#ifndef FIRESTONE_LIBSYNTH_SYMBOLIC_REFINEMENT_HPP
#define FIRESTONE_LIBSYNTH_SYMBOLIC_REFINEMENT_HPP

#include "CEGIS.hpp"
#include "SmtLib2Solver.hpp"
#include "SmtTypes.hpp"
#include <initializer_list>

namespace libstone::firestone::synth {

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

// One definition of checked operations, shared by symbolic and SyGuS export.
template<class Bind>
inline SmtTerm encode_smt_operation(Op op, std::span<const SmtTerm> args, Bind&& bind_integer) {
    const auto& a = args[0];
    const auto& b = args.size() > 1 ? args[1] : a;
    const auto& c = args.size() > 2 ? args[2] : a;
    std::string value, defined;
    if (op == Op::Not) {
        value = smt_call("not", {a.value});
        defined = a.defined;
    } else {
        defined = smt_call("and", {a.defined, b.defined});
        switch (op) {
        case Op::Ite: {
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
            value = bind_integer(smt_call("(_ extract 63 0)", {wide}));
            const auto fits = smt_call("=", {wide, smt_call(extend, {value})});
            defined = smt_call("and", {defined, fits});
            break;
        }
        default: throw std::logic_error("unexpected LibSynth expression operator");
        }
    }
    return {std::move(value), std::move(defined)};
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

            std::vector<SmtTerm> args;
            args.reserve(t->args().size());
            for (const auto& a : t->args()) args.push_back(recurse(recurse, a));
            auto result = encode_smt_operation(op, args, [&](const std::string& value) {
                return bind(Sort::Int, value);
            });
            if (op != Op::Add && op != Op::Sub && op != Op::Mul) result.value = bind(t->sort(), result.value);
            result.defined = bind(Sort::Bool, result.defined);
            return memo.emplace(t.get(), std::move(result)).first->second;
        };
        return visit(visit, root);
    }

    std::string query(std::string_view assertion, bool model = false) const {
        return (model ? "(set-option :produce-models true)\n" : "") + script_ + smt_call("assert", {assertion}) + "\n(check-sat)\n";
    }
};

inline SymbolicQueries refinement_queries(const Contract& contract, const Term& candidate, bool model = false) {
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
    SymbolicQueries out{writer.query(violation, model), {}};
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
struct SolverMeter {
    SearchBudget budget;
    std::size_t calls = 0;
    bool limited = false;

    bool begin() {
        if (deadline_elapsed(budget) || calls == budget.max_solver_calls) {
            limited = true;
            return false;
        }
        ++calls;
        return true;
    }
    bool done() {
        if (deadline_elapsed(budget)) limited = true;
        return !limited;
    }
    bool exhausted() const noexcept { return calls == budget.max_solver_calls; }
};

inline std::vector<std::string> input_symbols(std::size_t count) {
    std::vector<std::string> names;
    for (std::size_t i = 0; i < count; ++i) names.push_back("x" + std::to_string(i));
    return names;
}
inline Inputs checked_model(const SmtModelAnswer& answer, std::span<const Sort> signature) {
    if (!answer.inputs && signature.empty()) return {};
    if (!answer.inputs || !conforms(*answer.inputs, signature))
        throw std::invalid_argument("solver did not return a well-typed input model");
    return *answer.inputs;
}
inline void validate_model_status(const SmtModelAnswer& answer) {
    if (answer.status != SmtStatus::Sat && answer.status != SmtStatus::Unsat &&
        answer.status != SmtStatus::Unknown)
        throw std::invalid_argument("invalid SMT solver status");
    if (answer.status != SmtStatus::Sat && answer.inputs)
        throw std::invalid_argument("model supplied for a non-satisfiable status");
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

// Rich variant of verify_symbolic_refinement. Solver gets an SMT-LIB query
// through check-sat, plus the names to request via get-value only on sat.
template<class Solver>
VerificationResult verify_symbolic_refinement_with_witness(const Contract& contract,
                                                            const Term& candidate, Solver&& solver) {
    (void)validate_contract(contract);
    if (!candidate || candidate->sort() != contract.output || !well_typed(candidate, contract.inputs))
        throw std::invalid_argument("invalid contract candidate");
    const auto queries = detail::refinement_queries(contract, candidate, true);
    const auto names = detail::input_symbols(contract.inputs.size());
    const auto answer = solver(std::string_view(queries.violations), std::span<const std::string>(names));
    detail::validate_model_status(answer);
    if (answer.status == SmtStatus::Sat) {
        const auto inputs = detail::checked_model(answer, contract.inputs);
        FiniteDomain singleton;
        for (auto v : inputs) singleton.push_back({v});
        auto result = verify_refinement(contract, candidate, singleton, 1);
        if (result.status != Verification::Counterexample)
            throw std::invalid_argument("solver input model does not refute the candidate");
        return result;
    }
    if (answer.status == SmtStatus::Unknown)
        return {Verification::Unknown, Violation::None, 0, 0, std::nullopt};
    if (!queries.undefined_predicates.empty()) {
        const auto undefined = solver(std::string_view(queries.undefined_predicates),
                                      std::span<const std::string>{});
        detail::validate_model_status(undefined);
        if (undefined.status != SmtStatus::Unsat)
            return {Verification::Unknown, Violation::None, 0, 0, std::nullopt};
    }
    return {Verification::Valid, Violation::None, 0, 0, std::nullopt};
}

// A symbolic, checked analogue of finite_reference_oracle suitable for CEGIS.
// If the reference is partial, a defined input can still refute a candidate,
// but equivalence to a reference with any undefined input is Unknown.
template<class Solver>
auto symbolic_reference_oracle(Signature signature, Term reference, Solver&& solver,
                               SearchBudget budget = {}) {
    if (signature.size() > 128 ||
        !std::all_of(signature.begin(), signature.end(), valid_sort) ||
        !reference || !well_typed(reference, signature))
        throw std::invalid_argument("invalid symbolic reference");
    return [signature = std::move(signature), reference = std::move(reference),
            solver = std::forward<Solver>(solver), meter = detail::SolverMeter{budget}]
           (const Term& candidate) mutable -> OracleAnswer {
        if (!candidate || candidate->sort() != reference->sort() ||
            !well_typed(candidate, signature))
            throw std::invalid_argument("invalid symbolic oracle candidate");
        if (!meter.done()) return {Verification::Unknown, {}, true};
        detail::RefinementSmtWriter writer(signature);
        const auto expected = writer.encode(reference);
        const auto actual = writer.encode(candidate);
        const auto false_result = detail::smt_call("or", {
            detail::smt_call("not", {actual.defined}),
            detail::smt_call("distinct", {expected.value, actual.value})});
        const auto query = writer.query(detail::smt_call("and", {expected.defined, false_result}), true);
        const auto names = detail::input_symbols(signature.size());
        if (!meter.begin()) return {Verification::Unknown, {}, true};
        const auto answer = solver(std::string_view(query), std::span<const std::string>(names));
        if (!meter.done()) return {Verification::Unknown, {}, true};
        detail::validate_model_status(answer);
        if (answer.status == SmtStatus::Unknown && meter.exhausted())
            return {Verification::Unknown, {}, true};
        if (answer.status == SmtStatus::Sat) {
            auto inputs = detail::checked_model(answer, signature);
            auto value = evaluate(reference, inputs);
            if (!value || evaluate(candidate, inputs) == value)
                throw std::invalid_argument("solver input model does not refute the candidate");
            return {Verification::Counterexample, Example{std::move(inputs), *value}};
        }
        if (answer.status == SmtStatus::Unknown) return {Verification::Unknown, {}};
        if (expected.defined == "true") return {Verification::Valid, {}};
        if (!meter.begin()) return {Verification::Unknown, {}, true};
        const auto partial = writer.query(detail::smt_call("not", {expected.defined}));
        const auto definedness = solver(std::string_view(partial), std::span<const std::string>{});
        if (!meter.done()) return {Verification::Unknown, {}, true};
        detail::validate_model_status(definedness);
        if (definedness.status == SmtStatus::Unknown && meter.exhausted())
            return {Verification::Unknown, {}, true};
        return {definedness.status == SmtStatus::Unsat ? Verification::Valid : Verification::Unknown, {}};
    };
}

template<class Solver>
SearchResult synthesize_symbolic_refinement(const Grammar& grammar, HoleId root,
                                             const Contract& contract, Solver&& solver,
                                             SearchBudget budget = {},
                                             Strategy strategy = Strategy::BottomUp) {
    detail::validate_refinement_grammar(grammar, root, contract);
    detail::SolverMeter meter{budget};
    auto counted = [&](std::string_view query) {
        if (!meter.begin()) return SmtStatus::Unknown;
        const auto answer = solver(query);
        if (!meter.done()) return SmtStatus::Unknown;
        if (answer == SmtStatus::Unknown && meter.exhausted()) meter.limited = true;
        return answer;
    };
    SearchResult out;
    bool unknown = false;
    const auto report = enumerate_candidates(grammar, root, budget, strategy, [&](const Term& term) {
        const auto status = detail::solve_refinement(detail::refinement_queries(contract, term), counted);
        if (meter.limited) return true;
        if (status == Verification::Valid) { out.term = term; return true; }
        unknown |= status == Verification::Unknown;
        return false;
    });
    out.work = report.work;
    out.solver_calls = meter.calls;
    out.status = meter.limited ? SearchStatus::Limit : report.status;
    if (out.status == SearchStatus::Exhausted && unknown) out.status = SearchStatus::Unknown;
    if (out.status != SearchStatus::Found) out.term.reset();
    return out;
}

// The in-tree Headstone SMTLIB2 Session is the default solver. Caller-supplied
// solver callables remain available through the templates above. Every answer
// stays honest: SMTLIB2's unsupported QF_BV fragments map to Unknown.
inline Verification verify_symbolic_refinement(const Contract& contract,
                                               const Term& candidate) {
    SmtLib2Solver solver;
    return verify_symbolic_refinement(contract, candidate, solver);
}

inline VerificationResult verify_symbolic_refinement_with_witness(const Contract& contract,
                                                                  const Term& candidate) {
    SmtLib2Solver solver;
    return verify_symbolic_refinement_with_witness(contract, candidate, solver);
}

inline auto symbolic_reference_oracle(Signature signature, Term reference,
                                      SearchBudget budget = {}) {
    SmtLib2Solver solver;
    return symbolic_reference_oracle(std::move(signature), std::move(reference), solver, budget);
}

inline SearchResult synthesize_symbolic_refinement(const Grammar& grammar, HoleId root,
                                                   const Contract& contract,
                                                   SearchBudget budget = {},
                                                   Strategy strategy = Strategy::BottomUp) {
    SmtLib2Solver solver;
    return synthesize_symbolic_refinement(grammar, root, contract, solver, budget, strategy);
}

} // namespace libstone::firestone::synth
#endif
