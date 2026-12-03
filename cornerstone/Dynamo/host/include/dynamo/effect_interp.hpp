#ifndef DYNAMO_EFFECT_INTERP_HPP
#define DYNAMO_EFFECT_INTERP_HPP

// ===========================================================================
// A08 - Generic effect system and executable IR semantics.
//
// The interpreter is DERIVED FROM SEMANTIC DECLARATIONS, not a fixed opcode
// switch: `interpret` looks up an OperationDecl by name, binds the supplied
// inputs into an evaluation environment, and evaluates the operation's
// authoritative `OperationDecl.semantics` SemExpr via `dynamo::sem::eval`
// (already UB-free / modular / budgeted). Effects, definedness, termination and
// observables are derived by STRUCTURALLY WALKING the SemExpr tree (a
// declarative rule table, not an opcode dispatch), so the proof/rewrite facets
// can account for them from the same declarations.
//
// Depends ONLY on the frozen <dynamo/semantic.hpp> (C00). Header-only.
// ===========================================================================

#include <dynamo/semantic.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace dynamo {
namespace sem {
namespace a08 {

// --------------------------------------------------------------------------
// Outcome of interpreting one operation's semantics under a budget.
// `memory` and `slots` are the OBSERVABLE machine state after evaluation:
// addresses / slot names are keys, so all accesses to the same key ALIAS and
// the last write wins (an explicit aliasing model). -------------------------
struct ExecOutcome {
    bool terminated = false;   // normal completion: op found, no trap, no budget cutoff
    bool trapped = false;      // a Trap / division-by-zero trap fired
    EvalResult result;         // value produced by the semantics (undefined for void ops)
    std::map<std::uint64_t, std::uint64_t> memory;  // observable memory state
    std::map<std::string, std::uint64_t> slots;     // observable named state
    std::size_t steps = 0;     // evaluation steps consumed by sem::eval
};

// --------------------------------------------------------------------------
// Declarative node->effect derivation table. This is NOT an opcode-dispatch
// interpreter; it is a data table consulted while STRUCTURALLY WALKING a
// SemExpr. Concrete interpretation always goes through sem::eval. ------------
struct EffectRule {
    Op op;
    Effect effect;
};
inline constexpr EffectRule kEffectRules[] = {
    {Op::Load,       Effect::ReadsMemory},
    {Op::Store,      Effect::WritesMemory},
    {Op::Trap,       Effect::MayTrap},
    {Op::StateWrite, Effect::StateWrite},
    {Op::StateRead,  Effect::StateRead},
    {Op::Call,       Effect::External},
};

inline void accumulate_effects(const SemExpr& e, EffectSet& acc) {
    // Data-driven accumulation (no switch on Op): consult the derivation table.
    for (const auto& r : kEffectRules)
        if (r.op == e.op) acc.add(r.effect);
    // Recursive structural walk over the whole expression tree.
    for (const auto& a : e.args) accumulate_effects(a, acc);
}

inline EffectSet infer_effects(const SemExpr& e) {
    EffectSet acc;
    accumulate_effects(e, acc);
    if (acc.bits == 0) acc.add(Effect::Pure);   // "pure otherwise"
    return acc;
}

// --------------------------------------------------------------------------
// Definedness: true iff NO Undef/Poison/Trap node is reachable and NO division
// has a divisor that could be zero. Conservative: a non-constant divisor is
// treated as possibly-zero. -------------------------------------------------
inline bool is_undefinedness_node(Op o) {
    return o == Op::Undef || o == Op::Poison || o == Op::Trap;
}
inline bool is_division_node(Op o) {
    return o == Op::UDiv || o == Op::URem || o == Op::SDiv || o == Op::SRem;
}
inline bool divisor_provably_nonzero(const SemExpr& d, unsigned node_width) {
    if (d.op != Op::Const) return false;
    unsigned w = node_width ? node_width : (d.width ? d.width : 64);
    std::uint64_t dv = static_cast<std::uint64_t>(d.imm) & mask_of(w);
    return dv != 0;
}

inline bool definedness_preserved(const SemExpr& e) {
    if (is_undefinedness_node(e.op)) return false;
    if (is_division_node(e.op)) {
        if (e.args.size() < 2) return false;                 // malformed defensively
        if (!divisor_provably_nonzero(e.args[1], e.width)) return false;
    }
    for (const auto& a : e.args)
        if (!definedness_preserved(a)) return false;
    return true;
}

// --------------------------------------------------------------------------
// Termination: in this expression IR there are no loop constructs; the only
// source of potential non-termination / external control transfer is a Call
// node (which may re-enter the model recursion, bounded at runtime by the
// budget). Exposed so proof/rewrite facets can treat calls conservatively. ---
inline bool may_diverge(const SemExpr& e) {
    if (e.op == Op::Call) return true;
    for (const auto& a : e.args)
        if (may_diverge(a)) return true;
    return false;
}

// --------------------------------------------------------------------------
// Observables: memory / slots are the observable state. Reads of observable
// state, writes to it, and external calls all count as observable effects. ---
inline bool reads_observable_state(const SemExpr& e) {
    EffectSet f = infer_effects(e);
    return f.has(Effect::ReadsMemory) || f.has(Effect::StateRead);
}
inline bool writes_observable_state(const SemExpr& e) {
    EffectSet f = infer_effects(e);
    return f.has(Effect::WritesMemory) || f.has(Effect::StateWrite) ||
           f.has(Effect::External) || f.has(Effect::Observable);
}
inline bool has_observable_effects(const SemExpr& e) {
    return reads_observable_state(e) || writes_observable_state(e);
}

// --------------------------------------------------------------------------
// Consolidated semantic summary - the single helper proof/rewrite facets can
// consume for effects, definedness, termination and observables. -------------
struct SemanticSummary {
    EffectSet effects;
    bool definedness = false;
    bool terminating = false;
    bool observable = false;
    bool pure_total = false;
    std::string to_string() const {
        return "effects={" + effects.to_string() + "}" +
               " definedness=" + (definedness ? "true" : "false") +
               " terminating=" + (terminating ? "true" : "false") +
               " observable=" + (observable ? "true" : "false") +
               " pure_total=" + (pure_total ? "true" : "false");
    }
};
inline SemanticSummary summarize(const SemExpr& e) {
    SemanticSummary s;
    s.effects = infer_effects(e);
    s.definedness = definedness_preserved(e);
    s.terminating = !may_diverge(e);
    s.observable = has_observable_effects(e);
    s.pure_total = s.effects.pure() && s.definedness && s.terminating;
    return s;
}

// --------------------------------------------------------------------------
// Compare an operation's DECLARED effects with the effects mechanically
// DERIVED from its semantics tree. `declared_only` = conservative declared
// bits not derivable from the bare tree (safe); `inferred_only` = effects the
// semantics actually has that the declaration omitted (UNSOUND - a verifier
// should refuse to trust such a declaration). --------------------------------
inline constexpr Effect kAllEffects[] = {
    Effect::Pure, Effect::ReadsMemory, Effect::WritesMemory, Effect::MayTrap,
    Effect::MayDiverge, Effect::Observable, Effect::External, Effect::Control,
    Effect::StateRead, Effect::StateWrite
};
struct EffectComparison {
    bool match = false;
    EffectSet declared;
    EffectSet inferred;
    std::vector<Effect> declared_only;   // conservative bits not derivable from tree
    std::vector<Effect> inferred_only;   // derived bits NOT declared (unsound decl)
    std::string to_string() const {
        std::string r = std::string("match=") + (match ? "true" : "false") +
                        " declared={" + declared.to_string() + "}" +
                        " inferred={" + inferred.to_string() + "}";
        if (!declared_only.empty()) {
            r += " declared_only=[";
            for (auto e : declared_only) r += std::string(effect_name(e)) + " ";
            r += "]";
        }
        if (!inferred_only.empty()) {
            r += " inferred_only=[";
            for (auto e : inferred_only) r += std::string(effect_name(e)) + " ";
            r += "]";
        }
        return r;
    }
};
inline EffectComparison compare_effects(const OperationDecl& op) {
    EffectComparison c;
    c.declared = op.effects;
    c.inferred = infer_effects(op.semantics);
    for (Effect e : kAllEffects) {
        bool d = c.declared.has(e), i = c.inferred.has(e);
        if (d && !i) c.declared_only.push_back(e);
        if (i && !d) c.inferred_only.push_back(e);
    }
    c.match = c.declared_only.empty() && c.inferred_only.empty();
    return c;
}

// --------------------------------------------------------------------------
// Bounded OBSERVABLE equivalence of two concrete runs. This is EVIDENCE, not
// a universal equivalence proof (honouring the truth rules). ----------------
inline bool equivalent_observables(const ExecOutcome& a, const ExecOutcome& b) {
    if (a.trapped != b.trapped || a.terminated != b.terminated) return false;
    if (a.memory != b.memory || a.slots != b.slots) return false;
    if (a.result.defined != b.result.defined) return false;
    if (a.result.defined &&
        (a.result.value.bits != b.result.value.bits ||
         a.result.value.width != b.result.value.width)) return false;
    return true;
}

// --------------------------------------------------------------------------
// interpret - DERIVED interpreter (NO opcode switch).
//
// 6-arg overload: additionally seeds observable memory/slots before evaluation
// (for aliasing / load-after-store demonstrations). The exact 4-arg C10
// signature delegates to it with empty initial state. -----------------------
inline ExecOutcome interpret(const SemanticModel& model,
                             std::string_view op,
                             const std::map<std::string, Value>& inputs,
                             const Budget& budget,
                             const std::map<std::uint64_t, std::uint64_t>& initial_memory,
                             const std::map<std::string, std::uint64_t>& initial_slots);

inline ExecOutcome interpret(const SemanticModel& model,
                             std::string_view op,
                             const std::map<std::string, Value>& inputs,
                             const Budget& budget) {
    return interpret(model, op, inputs, budget, {}, {});
}

inline ExecOutcome interpret(const SemanticModel& model,
                             std::string_view op,
                             const std::map<std::string, Value>& inputs,
                             const Budget& budget,
                             const std::map<std::uint64_t, std::uint64_t>& initial_memory,
                             const std::map<std::string, std::uint64_t>& initial_slots) {
    ExecOutcome out;

    const OperationDecl* decl = model.find(op);
    if (decl == nullptr) {
        // Unsupported / missing operation: nothing executed, result stays
        // undefined, terminated=false. No silent approximation.
        return out;
    }

    // Bind inputs into an env keyed by operand names. Result names are also
    // mapped (as zero placeholders) so every declared name resolves. ---------
    std::map<std::string, Value> env = inputs;
    for (const auto& operand : decl->operands)
        if (env.find(operand.name) == env.end())
            env[operand.name] = Value{0, operand.type.width};
    for (const auto& res : decl->results)
        if (env.find(res.name) == env.end())
            env[res.name] = Value{0, res.type.width};

    // MachineState whose budgets come from Budget. --------------------------
    MachineState st;
    st.max_steps = budget.max_steps;
    st.max_call_depth = budget.max_depth;
    st.memory = initial_memory;
    st.slots = initial_slots;

    // DERIVED interpretation: evaluate the authoritative SemExpr through
    // dynamo::sem::eval (no fixed opcode dispatch). &model lets Call nodes
    // resolve and execute callee declarations (calls / external effects). ----
    out.result = eval(decl->semantics, env, st, &model, 0);

    out.memory = st.memory;
    out.slots = st.slots;
    out.steps = st.steps;
    out.trapped = st.trapped;
    out.terminated = !st.trapped && !st.budget_exhausted;
    return out;
}

} // namespace a08
} // namespace sem
} // namespace dynamo

#endif // DYNAMO_EFFECT_INTERP_HPP
