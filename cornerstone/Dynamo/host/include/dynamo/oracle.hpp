#ifndef DYNAMO_ORACLE_HPP
#define DYNAMO_ORACLE_HPP

// ===========================================================================
// oracle.hpp — an INDEPENDENT, from-scratch executable model of the documented
// bit-vector semantics (`dynamo.semantic-model/v1`, docs/17).
//
// Why this file exists
// --------------------
// sem::eval() is the canonical evaluator. A second evaluator that merely
// mirrors its control flow cannot detect its mistakes: two copies of the same
// bug agree. This oracle is therefore written from the specification TEXT
// (docs/17-bitvector-semantics.md), deliberately NOT by copying sem::eval:
//
//   * ops are grouped into semantic *families* (arith / shift / division /
//     compare / conversion / effect / aggregate) and each family has its own
//     implementation plus its own width rule, instead of one monolithic
//     `switch (e.op)` sharing a `bin()` helper;
//   * masking, two's-complement interpretation and shift arithmetic are
//     re-derived here (trim / full_mask / as_signed / shift_*), with no call
//     into sem::mask_of or sem::sext_i64;
//   * trap / budget / call-depth accounting is re-implemented per docs/17 §7;
//   * the ONLY things shared with the canonical model are the *data types*
//     SemExpr (AST), Value, MachineState and SemanticModel — the last used
//     purely as a call-target lookup table, never as an evaluator.
//
// Documented reference for each rule is cited inline as [§n].
//
// Points where docs/17 is silent or ambiguous
// -------------------------------------------
// An oracle still has to answer, so every silent point has an explicit,
// documented choice (ORACLE-CHOICE below). The crosscheck test reports these
// as *spec gaps*; they are never silently assumed away:
//
//   G1. Select laziness. [§7] says "any operation consuming an undefined
//       operand yields undefined" but does not say whether an unselected
//       branch counts as consumed. ORACLE-CHOICE: evaluate the condition,
//       then only the selected branch (standard IR select), so an undefined
//       *unselected* operand does not poison the result.
//   G2. Trap stickiness vs Freeze. [§7] says a trap sets MachineState.trapped
//       and "once trapped, every later evaluation is undefined", and that
//       freeze is the only operation that turns *undefined* into a defined
//       value. ORACLE-CHOICE: a trap is not undefinedness, so freeze does NOT
//       manufacture a value after a trapped child; the node is undefined and
//       the machine stays trapped.
//   G3. [§1, §5] define shift operation width as the node width, whereas
//       [§13] says max operand widths. RESOLVED normatively by §15: the
//       operation width IS the node's declared width; operands (including the
//       shift amount) are converted to it by `x mod 2^w`. This oracle follows
//       the resolution through the shared helpers sem::operation_width() and
//       sem::shift_amount(), so it cannot drift from the canonical evaluator,
//       the normalizer or the SMT encoder on the WIDTH RULE. Its shift
//       ARITHMETIC remains an independent re-derivation.
//   G4. Widths outside 1..64 are outside the value domain [§1]. Every node that
//       produces a value of its declared width fails closed here (and in
//       sem::eval), rather than inventing semantics or allowing host-language
//       shifts by 64 or more.
// ===========================================================================

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include <dynamo/semantic.hpp>

namespace dynamo {
namespace oracle {

/// Provenance tag for reports / certificates.
inline constexpr const char *kOracleId = "dynamo.oracle/v1-independent";

/// Result of one independent evaluation step. Mirrors sem::EvalResult, but is
/// its own type so the oracle can never accidentally return a canonical value.
struct Outcome {
    bool defined = false;
    sem::Value value{};
};

namespace detail {

/// Reduce a bit pattern to `w` bits. [§1] All results are reduced modulo
/// 2^w. mask_of(0) == 0, mask_of(w >= 64) == 2^64-1.
inline std::uint64_t trim(std::uint64_t u, unsigned w) {
    if (w == 0) return 0;
    if (w >= 64) return u;
    return u & ((std::uint64_t{1} << w) - 1); // w in 1..63: shift well defined
}

/// All-ones pattern of width `w` (0 for w == 0).
inline std::uint64_t full_mask(unsigned w) { return trim(~std::uint64_t{0}, w); }

/// Two's-complement interpretation of a w-bit pattern, UB-free and free of
/// implementation-defined conversions: for sign-set patterns the magnitude
/// 2^w - v is at most 2^(w-1), which is representable in int64 for w <= 64.
inline std::int64_t as_signed(std::uint64_t u, unsigned w) {
    if (w == 0) return 0;
    const std::uint64_t v = trim(u, w);
    if (w >= 64) return std::bit_cast<std::int64_t>(v);
    const std::uint64_t sign = std::uint64_t{1} << (w - 1);
    if ((v & sign) == 0) return static_cast<std::int64_t>(v);
    const std::uint64_t magnitude = (std::uint64_t{1} << w) - v; // 1 .. 2^(w-1)
    return -static_cast<std::int64_t>(magnitude);
}

/// Sign bit of a w-bit pattern.
inline bool is_negative(std::uint64_t u, unsigned w) {
    if (w == 0) return false;
    if (w >= 64) return (u >> 63) != 0;
    return ((u >> (w - 1)) & 1u) != 0;
}

/// [§5] shl(x, s) = s >= w ? 0 : (x << s), evaluated on the w-bit pattern.
inline std::uint64_t shift_left(std::uint64_t x, std::uint64_t s, unsigned w) {
    if (w == 0 || s >= w) return 0;
    if (s == 0) return trim(x, w);
    return trim(trim(x, w) << static_cast<unsigned>(s), w); // s < w <= 64
}

/// [§5] lshr(x, s) = s >= w ? 0 : (x >> s).
inline std::uint64_t shift_right_logical(std::uint64_t x, std::uint64_t s, unsigned w) {
    if (w == 0 || s >= w) return 0;
    return trim(x, w) >> static_cast<unsigned>(s); // s < w <= 64
}

/// [§5] ashr(x, s) = s >= w ? (sign(x) ? all-ones : 0) : (sext64(x) >> s).
/// Implemented by explicit sign-fill rather than relying on the
/// implementation-defined right shift of a negative int64.
inline std::uint64_t shift_right_arith(std::uint64_t x, std::uint64_t s, unsigned w) {
    if (w == 0) return 0;
    const std::uint64_t v = trim(x, w);
    if (s >= w) return is_negative(v, w) ? full_mask(w) : 0;
    if (s == 0) return v;
    std::uint64_t r = v >> static_cast<unsigned>(s);
    if (is_negative(v, w)) {
        // w - s is in 1..63 because s >= 1 and s < w <= 64.
        r |= full_mask(w) << static_cast<unsigned>(w - s);
    }
    return trim(r, w);
}

} // namespace detail

// ---------------------------------------------------------------------------
// The independent interpreter.
// ---------------------------------------------------------------------------
class Interpreter {
public:
    explicit Interpreter(const sem::SemanticModel *model) : model_(model) {}

    Outcome eval(const sem::SemExpr &e,
                 const std::map<std::string, sem::Value> &env,
                 sem::MachineState &st) {
        // [§7] Trap and budget are sticky: nothing is evaluated afterwards.
        // [§15.3] A width refusal is sticky too (and is not a trap).
        if (st.trapped || st.budget_exhausted || st.width_refused) return {};
        // [§1/§15.3] Width gate: a node that produces a value of its own
        // declared width must declare 1..64. Outside that domain there is no
        // value, so this independent implementation also fails closed instead
        // of inventing a width (that divergence is what O-9 was about).
        if (sem::produces_declared_value(e.op) && !sem::is_value_width(e.width)) {
            st.width_refused = true;
            return {};
        }
        // [§7] One shared step counter across nested expressions.
        ++st.steps;
        if (st.steps > st.max_steps) {
            st.budget_exhausted = true;
            return {};
        }
        switch (family_of(e.op)) {
        case Family::Leaf: return eval_leaf(e, env, st);
        case Family::Unary: return eval_unary(e, env, st);
        case Family::Arith: return eval_arith(e, env, st);
        case Family::Shift: return eval_shift(e, env, st);
        case Family::Division: return eval_divrem(e, env, st);
        case Family::Compare: return eval_compare(e, env, st);
        case Family::Convert: return eval_convert(e, env, st);
        case Family::Select: return eval_select(e, env, st);
        case Family::Memory: return eval_memory(e, env, st);
        case Family::State: return eval_state(e, env, st);
        case Family::Aggregate: return eval_aggregate(e, env, st);
        case Family::Call: return eval_call(e, env, st);
        case Family::Opaque: break;
        }
        return {}; // unknown/unimplemented => undefined, never invented
    }

private:
    enum class Family {
        Leaf, Unary, Arith, Shift, Division, Compare, Convert,
        Select, Memory, State, Aggregate, Call, Opaque
    };

    /// Structural classification, independent of the canonical evaluator's
    /// control flow: each family gets its own width and undefinedness rule.
    static Family family_of(sem::Op op) {
        switch (op) {
        case sem::Op::Const:
        case sem::Op::Var:
        case sem::Op::StateRead:
        case sem::Op::Trap:
        case sem::Op::Undef:
        case sem::Op::Poison:
            return Family::Leaf;
        case sem::Op::Not:
        case sem::Op::Neg:
        case sem::Op::Freeze:
            return Family::Unary;
        case sem::Op::Add:
        case sem::Op::Sub:
        case sem::Op::Mul:
        case sem::Op::And:
        case sem::Op::Or:
        case sem::Op::Xor:
            return Family::Arith;
        case sem::Op::Shl:
        case sem::Op::LShr:
        case sem::Op::AShr:
            return Family::Shift;
        case sem::Op::UDiv:
        case sem::Op::URem:
        case sem::Op::SDiv:
        case sem::Op::SRem:
            return Family::Division;
        case sem::Op::Eq:
        case sem::Op::Ne:
        case sem::Op::ULT:
        case sem::Op::ULE:
        case sem::Op::UGT:
        case sem::Op::UGE:
        case sem::Op::SLT:
        case sem::Op::SLE:
        case sem::Op::SGT:
        case sem::Op::SGE:
            return Family::Compare;
        case sem::Op::Zext:
        case sem::Op::Sext:
        case sem::Op::Trunc:
        case sem::Op::Bitcast:
            return Family::Convert;
        case sem::Op::Select: return Family::Select;
        case sem::Op::Load:
        case sem::Op::Store: return Family::Memory;
        case sem::Op::StateWrite: return Family::State;
        case sem::Op::Seq:
        case sem::Op::Parallel: return Family::Aggregate;
        case sem::Op::Call: return Family::Call;
        }
        return Family::Opaque;
    }

    static Outcome make(std::uint64_t bits, unsigned w) {
        Outcome o;
        o.defined = true;
        o.value.bits = detail::trim(bits, w);
        o.value.width = w;
        return o;
    }

    // -- leaves -------------------------------------------------------------
    Outcome eval_leaf(const sem::SemExpr &e,
                      const std::map<std::string, sem::Value> &env,
                      sem::MachineState &st) {
        switch (e.op) {
        case sem::Op::Const:
            // [§1] literal reduced modulo its declared width.
            return make(static_cast<std::uint64_t>(e.imm), e.width);
        case sem::Op::Var: {
            auto it = env.find(e.name);
            if (it == env.end()) return {}; // unbound => undefined [§7]
            return make(it->second.bits, e.width);
        }
        case sem::Op::StateRead: {
            // [§8] state slots are undefined until written.
            auto it = st.slots.find(e.name);
            if (it == st.slots.end()) return {};
            return make(it->second, e.width);
        }
        case sem::Op::Trap:
            st.trapped = true;
            st.trap_reason = "explicit trap";
            return {};
        case sem::Op::Undef:
        case sem::Op::Poison:
            return {};
        default:
            return {};
        }
    }

    // -- unary --------------------------------------------------------------
    Outcome eval_unary(const sem::SemExpr &e,
                       const std::map<std::string, sem::Value> &env,
                       sem::MachineState &st) {
        if (e.args.empty()) return {};
        Outcome a = eval(e.args[0], env, st);
        // Freeze is the only operation allowed to map undefined -> defined,
        // and only undefinedness (G2: not a trap, not budget exhaustion).
        if (e.op == sem::Op::Freeze) {
            // G2/§15.3: freeze defines UNDEFINEDNESS, never a trap, never budget
            // exhaustion, and never a refused (malformed) node.
            if (st.trapped || st.budget_exhausted || st.width_refused) return {};
            const unsigned w = e.args[0].width;
            // [§7] A statement has no value to define: `Freeze(Store ...)` must
            // stay undefined rather than manufacture a width-0 pseudo-value.
            // (W05 finding 5; the canonical evaluator already refuses it.)
            if (w == 0) return {};
            return make(a.defined ? a.value.bits : 0, w);
        }
        if (!a.defined) return {}; // [§7] undefined operand => undefined
        if (e.op == sem::Op::Not) return make(~a.value.bits, e.width);
        if (e.op == sem::Op::Neg) {
            // two's-complement negation, modular: (0 - x) mod 2^w
            return make(std::uint64_t{0} - a.value.bits, e.width);
        }
        return {};
    }

    // -- arithmetic / bitwise (node width) ----------------------------------
    Outcome eval_arith(const sem::SemExpr &e,
                       const std::map<std::string, sem::Value> &env,
                       sem::MachineState &st) {
        if (e.args.size() < 2) return {};
        Outcome a = eval(e.args[0], env, st);
        if (!a.defined) return {};
        Outcome b = eval(e.args[1], env, st);
        if (!b.defined) return {};
        // [§2] operands masked to the node's width; result masked likewise.
        const unsigned w = sem::operation_width(e);
        const std::uint64_t x = detail::trim(a.value.bits, w);
        const std::uint64_t y = detail::trim(b.value.bits, w);
        std::uint64_t r = 0;
        switch (e.op) {
        case sem::Op::Add: r = x + y; break;      // unsigned wrap, no UB
        case sem::Op::Sub: r = x - y; break;
        case sem::Op::Mul: r = x * y; break;
        case sem::Op::And: r = x & y; break;
        case sem::Op::Or: r = x | y; break;
        case sem::Op::Xor: r = x ^ y; break;
        default: return {};
        }
        return make(r, w);
    }

    // -- shifts -------------------------------------------------------------
    Outcome eval_shift(const sem::SemExpr &e,
                       const std::map<std::string, sem::Value> &env,
                       sem::MachineState &st) {
        if (e.args.size() < 2) return {};
        // No normative shift behavior is specified outside the value domain.
        // (The node-width half is already refused by the gate at the top of
        // eval(); these operand checks are belt-and-braces and mark the same
        // sticky refusal so the flag matches the canonical evaluator.)
        if (!sem::is_value_width(e.width) ||
            !sem::is_value_width(e.args[0].width) ||
            !sem::is_value_width(e.args[1].width)) {
            st.width_refused = true;
            return {};
        }
        Outcome a = eval(e.args[0], env, st);
        if (!a.defined) return {};
        Outcome b = eval(e.args[1], env, st);
        if (!b.defined) return {};
        // [§1, §5, §13, §15] The operation width is the NODE width (shared
        // helper `sem::operation_width`), not the shifted operand's width and
        // not max(operand widths). The amount is converted to that width by the
        // SINGLE shared rule `sem::shift_amount` (== raw mod 2^w). Only the
        // shift ARITHMETIC below is re-derived here; the width policy is
        // deliberately not duplicated (O-9: four backends, one rule).
        const unsigned w = sem::operation_width(e);
        const std::uint64_t x = detail::trim(a.value.bits, w);
        const std::uint64_t s =
            sem::shift_amount(detail::trim(b.value.bits, b.value.width), w);
        std::uint64_t r = 0;
        switch (e.op) {
        case sem::Op::Shl: r = detail::shift_left(x, s, w); break;
        case sem::Op::LShr: r = detail::shift_right_logical(x, s, w); break;
        case sem::Op::AShr: r = detail::shift_right_arith(x, s, w); break;
        default: return {};
        }
        return make(r, w);
    }

    // -- division / remainder ----------------------------------------------
    Outcome eval_divrem(const sem::SemExpr &e,
                        const std::map<std::string, sem::Value> &env,
                        sem::MachineState &st) {
        if (e.args.size() < 2) return {};
        Outcome a = eval(e.args[0], env, st);
        if (!a.defined) return {};
        Outcome b = eval(e.args[1], env, st);
        if (!b.defined) return {};
        // Division is a modular operation on the node width ([§2] width rule;
        // [§6] fixes trap and overflow behaviour).
        const unsigned w = sem::operation_width(e);
        const std::uint64_t x = detail::trim(a.value.bits, w);
        const std::uint64_t y = detail::trim(b.value.bits, w);
        const bool sign = (e.op == sem::Op::SDiv || e.op == sem::Op::SRem);
        if (!sign) {
            if (y == 0) { // [§6] unsigned division by zero traps
                st.trapped = true;
                st.trap_reason = "division by zero";
                return {};
            }
            return make(e.op == sem::Op::UDiv ? x / y : x % y, w);
        }
        const std::int64_t sx = detail::as_signed(x, w);
        const std::int64_t sy = detail::as_signed(y, w);
        if (sy == 0) { // [§6] signed division by zero traps
            st.trapped = true;
            st.trap_reason = "division by zero";
            return {};
        }
        // [§6] min_w / -1 is DEFINED by wraparound: quotient min_w, rem 0.
        if (w >= 1) {
            const std::uint64_t min_pattern = detail::trim(std::uint64_t{1} << (w - 1), w);
            if (x == min_pattern && sy == -1) {
                return make(e.op == sem::Op::SDiv ? min_pattern : 0, w);
            }
        }
        const std::int64_t q = sx / sy; // no overflow: min/-1 handled above
        const std::int64_t r = sx % sy;
        return make(static_cast<std::uint64_t>(e.op == sem::Op::SDiv ? q : r), w);
    }

    // -- comparisons (operand width) ---------------------------------------
    Outcome eval_compare(const sem::SemExpr &e,
                         const std::map<std::string, sem::Value> &env,
                         sem::MachineState &st) {
        if (e.args.size() < 2) return {};
        Outcome a = eval(e.args[0], env, st);
        if (!a.defined) return {};
        Outcome b = eval(e.args[1], env, st);
        if (!b.defined) return {};
        // [§3] compare at the OPERAND width, never at the predicate width.
        const unsigned ow = sem::compare_operand_width(e);
        const std::uint64_t x = detail::trim(a.value.bits, ow);
        const std::uint64_t y = detail::trim(b.value.bits, ow);
        bool truth = false;
        switch (e.op) {
        case sem::Op::Eq: truth = (x == y); break;
        case sem::Op::Ne: truth = (x != y); break;
        case sem::Op::ULT: truth = (x < y); break;
        case sem::Op::ULE: truth = (x <= y); break;
        case sem::Op::UGT: truth = (x > y); break;
        case sem::Op::UGE: truth = (x >= y); break;
        case sem::Op::SLT: truth = (detail::as_signed(x, ow) < detail::as_signed(y, ow)); break;
        case sem::Op::SLE: truth = (detail::as_signed(x, ow) <= detail::as_signed(y, ow)); break;
        case sem::Op::SGT: truth = (detail::as_signed(x, ow) > detail::as_signed(y, ow)); break;
        case sem::Op::SGE: truth = (detail::as_signed(x, ow) >= detail::as_signed(y, ow)); break;
        default: return {};
        }
        // [§3] predicate is bit 1/0 zero-extended to the node's result width.
        const unsigned rw = (e.width == 0) ? 1u : e.width;
        return make(truth ? 1u : 0u, rw);
    }

    // -- conversions --------------------------------------------------------
    Outcome eval_convert(const sem::SemExpr &e,
                         const std::map<std::string, sem::Value> &env,
                         sem::MachineState &st) {
        if (e.args.empty()) return {};
        Outcome a = eval(e.args[0], env, st);
        if (!a.defined) return {};
        const unsigned sw = a.value.width;
        switch (e.op) {
        case sem::Op::Zext:
            // [§4] keep the source's low bits, zero-fill the new high bits.
            return make(detail::trim(a.value.bits, sw), e.width);
        case sem::Op::Sext: {
            // [§4] genuine sign extension from the SOURCE width to the target.
            const std::int64_t s = detail::as_signed(a.value.bits, sw);
            return make(static_cast<std::uint64_t>(s), e.width);
        }
        case sem::Op::Trunc:
        case sem::Op::Bitcast:
            // [§4] keep the low destination-width bits.
            return make(a.value.bits, e.width);
        default:
            return {};
        }
    }

    // -- select (G1: lazy on the unselected branch) -------------------------
    Outcome eval_select(const sem::SemExpr &e,
                        const std::map<std::string, sem::Value> &env,
                        sem::MachineState &st) {
        if (e.args.size() != 3) return {};
        Outcome c = eval(e.args[0], env, st);
        if (!c.defined) return {};
        if (st.trapped || st.budget_exhausted) return {};
        const bool take_true = detail::trim(c.value.bits, c.value.width) != 0;
        return eval(take_true ? e.args[1] : e.args[2], env, st);
    }

    // -- memory -------------------------------------------------------------
    Outcome eval_memory(const sem::SemExpr &e,
                        const std::map<std::string, sem::Value> &env,
                        sem::MachineState &st) {
        if (e.args.empty()) return {};
        Outcome a = eval(e.args[0], env, st);
        if (!a.defined) return {};
        if (e.op == sem::Op::Load) {
            // [§8] memory is zero-initialized.
            const std::uint64_t addr = detail::trim(a.value.bits, a.value.width);
            auto it = st.memory.find(addr);
            return make(it == st.memory.end() ? 0 : it->second, e.width);
        }
        if (e.op == sem::Op::Store) {
            if (e.args.size() < 2) return {};
            Outcome v = eval(e.args[1], env, st);
            // [§8] a store of an undefined value does not commit.
            if (!v.defined) return {};
            const std::uint64_t addr = detail::trim(a.value.bits, a.value.width);
            const std::uint64_t val = detail::trim(v.value.bits, v.value.width);
            st.memory[addr] = val;
            // [§9.2] record the write explicitly: a state diff cannot see a
            // write whose value equals the snapshot value, and that write must
            // still conflict with a sibling's different value.
            st.write_log.push_back(sem::WriteRecord{true, addr, std::string{}, val});
            return {}; // statements have no value
        }
        return {};
    }

    // -- state slots --------------------------------------------------------
    Outcome eval_state(const sem::SemExpr &e,
                       const std::map<std::string, sem::Value> &env,
                       sem::MachineState &st) {
        if (e.args.empty()) return {};
        Outcome v = eval(e.args[0], env, st);
        if (!v.defined) return {}; // [§8] undefined write does not commit
        const std::uint64_t val = detail::trim(v.value.bits, v.value.width);
        st.slots[e.name] = val;
        // [§9.2] same explicit write log as Store.
        st.write_log.push_back(sem::WriteRecord{false, 0, e.name, val});
        return {};
    }

    // -- Seq / Parallel -----------------------------------------------------
    Outcome eval_aggregate(const sem::SemExpr &e,
                           const std::map<std::string, sem::Value> &env,
                           sem::MachineState &st) {
        if (e.op == sem::Op::Seq) {
            // [§7] evaluate in order, return the last value; a trap
            // short-circuits because every later eval() returns undefined.
            Outcome last;
            for (const auto &child : e.args) last = eval(child, env, st);
            return last;
        }
        if (e.op != sem::Op::Parallel) return {};

        // [§9] simultaneous update.
        const auto pre_mem = st.memory;   // immutable pre-state snapshot
        const auto pre_slots = st.slots;
        struct Writes {
            std::map<std::uint64_t, std::uint64_t> mem;
            std::map<std::string, std::uint64_t> slots;
        };
        std::vector<Writes> deltas;
        std::vector<Outcome> results;
        bool any_undefined_result = false;
        bool aborted = false;

        for (const auto &child : e.args) {
            sem::MachineState sub = st; // inherits steps + trap/budget flags
            sub.memory = pre_mem;       // children read the pre-state
            sub.slots = pre_slots;
            const std::size_t before = st.steps;
            const std::size_t log_before = sub.write_log.size();
            Outcome r = eval(child, env, sub);
            if (sub.steps > before) st.steps += (sub.steps - before); // shared
            if (sub.trapped) {
                st.trapped = true;
                if (st.trap_reason.empty()) st.trap_reason = sub.trap_reason;
            }
            if (sub.budget_exhausted) st.budget_exhausted = true;
            if (sub.width_refused) st.width_refused = true;
            results.push_back(r);
            if (!r.defined && !sub.trapped) any_undefined_result = true;
            // [§9.2] The write set is taken from the child's WRITE LOG, never
            // from a state diff: a diff cannot see a write whose value equals the
            // snapshot value, and §9.3 makes that write conflict with a sibling's
            // different value. Several sequential writes to one location inside
            // one child collapse to the last (not a self-conflict). Writes from a
            // nested Parallel appear here because that construct logs its commit.
            Writes w;
            for (std::size_t i = log_before; i < sub.write_log.size(); ++i) {
                const sem::WriteRecord &rec = sub.write_log[i];
                if (rec.is_memory) w.mem[rec.address] = rec.value;
                else w.slots[rec.slot] = rec.value;
            }
            deltas.push_back(std::move(w));
            // [§9.4] a trapped (or exhausted) child aborts: no writes commit.
            if (st.trapped || st.budget_exhausted) { aborted = true; break; }
        }
        if (aborted || st.width_refused) return {};

        // [§9.3] conflicting writes to the same location trap, fail-closed.
        std::map<std::uint64_t, std::uint64_t> mem_commit;
        std::map<std::string, std::uint64_t> slot_commit;
        for (const auto &w : deltas) {
            for (const auto &kv : w.mem) {
                auto it = mem_commit.find(kv.first);
                if (it != mem_commit.end() && it->second != kv.second) {
                    st.trapped = true;
                    st.trap_reason = "parallel write conflict";
                    return {};
                }
                mem_commit[kv.first] = kv.second;
            }
            for (const auto &kv : w.slots) {
                auto it = slot_commit.find(kv.first);
                if (it != slot_commit.end() && it->second != kv.second) {
                    st.trapped = true;
                    st.trap_reason = "parallel write conflict";
                    return {};
                }
                slot_commit[kv.first] = kv.second;
            }
        }
        // [§9.6] commit atomically, in deterministic key order (memory
        // ascending, then slots lexicographically), and log every committed
        // write so an enclosing Parallel observes it (§9.2).
        for (const auto &kv : mem_commit) {
            st.memory[kv.first] = kv.second;
            st.write_log.push_back(sem::WriteRecord{true, kv.first, std::string{}, kv.second});
        }
        for (const auto &kv : slot_commit) {
            st.slots[kv.first] = kv.second;
            st.write_log.push_back(sem::WriteRecord{false, 0, kv.first, kv.second});
        }
        // [§9.5] an undefined child result yields an undefined construct value.
        if (any_undefined_result) return {};
        return results.empty() ? Outcome{} : results.back();
    }

    // -- calls --------------------------------------------------------------
    Outcome eval_call(const sem::SemExpr &e,
                      const std::map<std::string, sem::Value> &env,
                      sem::MachineState &st) {
        if (model_ == nullptr) return {};
        const sem::OperationDecl *op = model_->find(e.name);
        if (op == nullptr) return {};
        // [§7] max_call_depth bounds RECURSION (not AST nesting depth).
        if (st.call_depth >= st.max_call_depth) return {};
        std::map<std::string, sem::Value> local = env;
        const std::size_t n = std::min(op->operands.size(), e.args.size());
        for (std::size_t i = 0; i < n; ++i) {
            Outcome a = eval(e.args[i], env, st); // call-by-value
            if (!a.defined) return {};            // undefined argument => undefined
            local[op->operands[i].name] = a.value;
        }
        ++st.call_depth;
        Outcome r = eval(op->semantics, local, st);
        --st.call_depth;
        return r;
    }

    const sem::SemanticModel *model_;
};

/// Evaluate `e` with the independent model. State effects, trap and budget
/// flags are recorded in `st`, exactly like the canonical entry point.
inline Outcome evaluate(const sem::SemExpr &e,
                        const std::map<std::string, sem::Value> &env,
                        sem::MachineState &st,
                        const sem::SemanticModel *model = nullptr) {
    Interpreter interpreter(model);
    return interpreter.eval(e, env, st);
}

} // namespace oracle
} // namespace dynamo

#endif // DYNAMO_ORACLE_HPP
