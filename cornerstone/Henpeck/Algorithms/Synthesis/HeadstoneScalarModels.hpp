#pragma once
#include <libproof/LibProof.hpp>
#include <smtlib2/session.hpp>

namespace henpeck::algorithms::synthesis::detail {
namespace p = Firestone::proof;

// Witness-only adapter for Session's bounded scalar disjunction search.
// Names are generated locally; no source name is interpolated into a script.
class ScalarScript {
    p::Budget& budget_;
    std::map<p::Term, std::string> names_;
    std::size_t nodes_ = 0;
    std::string script_;

    void append(std::string_view text) {
        budget_.tick(text.size() + 1);
        const auto cap = budget_.limits().bytes / 1024;
        p::bounded(script_.size() <= cap && text.size() <= cap - script_.size(),
                   "scalar SMT script size limit");
        script_.append(text);
    }
    void term(const p::Term& t, std::size_t depth) {
        budget_.depth(depth);
        p::bounded(depth <= p::structural_depth, "scalar SMT structural depth limit");
        budget_.tick();
        p::bounded(++nodes_ <= budget_.limits().nodes / 64, "scalar SMT term limit");
        const auto kind = t.type().kind();
        if (kind != p::Sort::Bool && kind != p::Sort::Int)
            throw p::Error("unsupported scalar SMT sort", p::Status::Unknown);
        switch (t.op()) {
        case p::Op::Free: {
            const auto i = names_.find(t);
            if (i == names_.end()) throw p::Error("unbound scalar SMT input", p::Status::Unknown);
            append(i->second);
            return;
        }
        case p::Op::True: append("true"); return;
        case p::Op::False: append("false"); return;
        case p::Op::Number: {
            const auto& n = t.symbol();
            if (!n.empty() && n.front() == '-') {
                append("(- "); append(std::string_view(n).substr(1)); append(")");
            } else append(n);
            return;
        }
        default: break;
        }
        const char* op = nullptr;
        switch (t.op()) {
        case p::Op::Not: op = "not"; break;
        case p::Op::And: op = "and"; break;
        case p::Op::Or: op = "or"; break;
        case p::Op::Imp: op = "=>"; break;
        case p::Op::Equal: op = "="; break;
        case p::Op::Add: op = "+"; break;
        case p::Op::Sub: case p::Op::Neg: op = "-"; break;
        case p::Op::Mul: op = "*"; break;
        case p::Op::Le: op = "<="; break;
        case p::Op::Lt: op = "<"; break;
        default: throw p::Error("unsupported scalar SMT operator", p::Status::Unknown);
        }
        append("("); append(op);
        for (const auto& a : t.args()) { append(" "); term(a, depth + 1); }
        append(")");
    }
    // Push the outer negation through connectives so Session can split the
    // resulting top-level disjunctions; nested unsupported forms stay unknown.
    void negated(const p::Term& t, std::size_t depth) {
        budget_.depth(depth);
        p::bounded(depth <= p::structural_depth, "scalar SMT structural depth limit");
        budget_.tick();
        if (t.op() == p::Op::True) { append("false"); return; }
        if (t.op() == p::Op::False) { append("true"); return; }
        if (t.op() == p::Op::Not) { term(t.args()[0], depth + 1); return; }
        if (t.op() == p::Op::And || t.op() == p::Op::Or) {
            append(t.op() == p::Op::And ? "(or" : "(and");
            for (const auto& a : t.args()) { append(" "); negated(a, depth + 1); }
            append(")");
            return;
        }
        if (t.op() == p::Op::Imp) {
            append("(and "); term(t.args()[0], depth + 1);
            append(" "); negated(t.args()[1], depth + 1); append(")");
            return;
        }
        append("(not "); term(t, depth + 1); append(")");
    }
public:
    ScalarScript(const std::vector<p::Term>& inputs, p::Budget& budget) : budget_(budget) {
        append("(set-option :produce-models true)(set-logic QF_LIA)");
        for (const auto& v : inputs) {
            const auto kind = v.type().kind();
            if (kind != p::Sort::Bool && kind != p::Sort::Int)
                throw p::Error("unsupported scalar SMT input", p::Status::Unknown);
            const auto name = "hp_scalar_" + std::to_string(names_.size());
            if (!names_.emplace(v, name).second)
                throw p::Error("duplicate scalar SMT input", p::Status::Unknown);
            append("(declare-const "); append(name);
            append(kind == p::Sort::Int ? " Int)" : " Bool)");
        }
    }
    void assertions(const p::Judgment& goal) {
        for (const auto& a : goal.assumptions) { append("(assert "); term(a, 1); append(")"); }
        append("(assert "); negated(goal.conclusion, 1); append(")(check-sat)");
    }
    const std::string& script() const { return script_; }
    const auto& names() const { return names_; }
};

inline std::optional<p::Values> headstone_scalar_model(const p::Judgment& goal,
        const std::vector<p::Term>& inputs, p::Budget& budget) {
    if (std::none_of(inputs.begin(), inputs.end(), [](const auto& v) {
            return v.type().kind() == p::Sort::Int;
        })) return {};
    auto local = budget.limits();
    local.steps = std::min<std::size_t>((local.steps - budget.used()) / 8, 100000);
    if (local.steps < 1024 || local.nodes < 64 || local.bytes < 1024) return {};
    p::Budget translation(local);
    bool charged = false;
    try {
        ScalarScript script(inputs, translation);
        script.assertions(goal);
        // Session currently budgets each branch separately, with at most 64
        // branch nodes. Reserve the entire slice, rather than charging only
        // the successful branch. No UNSAT/unknown result is proof evidence.
        auto sat_limits = smtlib2::SatLimits{};
        sat_limits.max_work = (local.steps - translation.used()) / 512;
        sat_limits.max_depth = local.depth;
        sat_limits.max_cnf_variables = std::min(sat_limits.max_cnf_variables, local.nodes / 64);
        sat_limits.max_cnf_literals = std::min(sat_limits.max_cnf_literals, local.bytes / 1024);
        sat_limits.max_bv_gates = std::min(sat_limits.max_bv_gates, local.nodes / 64);
        if (!sat_limits.max_work) { budget.tick(translation.used()); return {}; }
        budget.tick(local.steps);
        charged = true;
        smtlib2::Session session(std::min<std::size_t>(inputs.size(), local.nodes / 64), sat_limits);
        smtlib2::Limits read;
        read.max_input_bytes = std::min(read.max_input_bytes, local.bytes / 1024);
        read.max_tokens = std::min(read.max_tokens, local.nodes / 16);
        read.max_depth = std::min(read.max_depth, local.depth);
        const auto responses = session.execute(script.script(), read);
        if (responses.empty() || responses.back().text != "sat") return {};
        const auto models = session.execute("(get-model)", read);
        if (models.empty()) return {};
        p::Values values;
        const auto* ints = std::get_if<smtlib2::IntModelResponse>(&models.back().payload);
        const auto* mixed = std::get_if<smtlib2::ScalarModelResponse>(&models.back().payload);
        for (const auto& [term, name] : script.names()) {
            if (ints) {
                const auto i = ints->bindings.find(name);
                if (i == ints->bindings.end() || term.type().kind() != p::Sort::Int) return {};
                values.emplace(term, i->second);
            } else if (mixed) {
                const auto i = mixed->bindings.find(name);
                if (i == mixed->bindings.end() ||
                    i->second.width != (term.type().kind() == p::Sort::Int ? -1 : 0)) return {};
                values.emplace(term, i->second.value);
            } else return {};
        }
        return values;
    } catch (const p::Error& e) {
        if (e.status() != p::Status::Unknown && e.status() != p::Status::ResourceLimit) throw;
    } catch (const smtlib2::Error&) {
    } catch (const std::bad_alloc&) {
    }
    // The full slice is already charged if Session was invoked.
    if (!charged) budget.tick(translation.used());
    return {};
}
} // namespace henpeck::algorithms::synthesis::detail
