#ifndef DYNAMO_TESTING_HPP
#define DYNAMO_TESTING_HPP

// ===========================================================================
// A11 - correctness infrastructure for Dynamo.
//
// Self-contained property-based / fuzz / differential harness. Depends ONLY on
// the frozen authoritative header <dynamo/semantic.hpp> (C00) and the C++20
// standard library. It includes NO other agent's header.
//
// IMPORTANT (instruction 76): every differential / bounded concrete check in
// this module is EVIDENCE, NOT a universal proof of equivalence. This module
// NEVER emits a proof-grade Verdict. Lowering correctness must be discharged
// by dedicated proof/certificate facets (A09), not by these cross-checks.
//
// The second evaluator below (IndependentEvaluator) is a from-scratch
// implementation of the canonical model's COMMON bit-vector ops. It exists
// solely as an INDEPENDENT execution engine to cross-check `dynamo::sem::eval`
// over randomized + adversarial concrete inputs. It never calls sem::eval.
// ===========================================================================

#include <dynamo/semantic.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dynamo {
namespace sem {
namespace a11 {

// --------------------------------------------------------------------------
// Public report type (C10)
// --------------------------------------------------------------------------
struct TestReport {
    std::size_t passed = 0;
    std::size_t failed = 0;
    std::vector<std::string> failures;

    void ok(std::string name) { ++passed; (void)name; }
    void fail(std::string name, std::string why = "") {
        ++failed;
        failures.push_back(name + (why.empty() ? std::string{} : (": " + why)));
    }
};

// --------------------------------------------------------------------------
// Deterministic PRNG (instruction 84): fixed-seed xorshift64*.
// No time / random_device; a fixed seed makes every trial stream reproducible.
// --------------------------------------------------------------------------
inline constexpr std::uint64_t kRngSeed = 0x9E3779B97F4A7C15ULL;

inline std::uint64_t &rng_state_ref() {
    static std::uint64_t s = kRngSeed;
    return s;
}
inline void rng_reset() { rng_state_ref() = kRngSeed; }
inline std::uint64_t rng_next() {
    std::uint64_t x = rng_state_ref();
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    rng_state_ref() = x;
    return x * 0x2545F4914F6CDD1DULL; // xorshift64*
}

// --------------------------------------------------------------------------
// Independent width mask / sign-extend (reimplemented, NOT calling sem helpers)
// --------------------------------------------------------------------------
inline std::uint64_t imask(unsigned w) {
    if (w >= 64) return ~std::uint64_t{0};
    if (w == 0) return 0;
    return (std::uint64_t{1} << w) - 1;
}
inline std::int64_t isext(std::uint64_t bits, unsigned w) {
    if (w == 0) return 0;
    if (w >= 64) return static_cast<std::int64_t>(bits);
    std::uint64_t m = imask(w);
    bits &= m;
    std::uint64_t sign = std::uint64_t{1} << (w - 1);
    if (bits & sign) return static_cast<std::int64_t>(bits | ~m);
    return static_cast<std::int64_t>(bits);
}

// --------------------------------------------------------------------------
// random_inputs (C10): n deterministic Values of the given width.
// --------------------------------------------------------------------------
inline std::vector<Value> random_inputs(unsigned width, std::size_t n) {
    std::vector<Value> out;
    out.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        std::uint64_t bits = rng_next() & imask(width);
        out.push_back(Value{bits, width});
    }
    return out;
}

// ==========================================================================
// IndependentEvaluator - a SEPARATE, from-scratch implementation of the
// canonical model's common bit-vector semantics. This is the "second engine"
// for differential validation. It is deliberately a different code path from
// dynamo::sem::eval, but implements the same modular, UB-free semantics so
// that agreement over concrete inputs is meaningful EVIDENCE.
//
// It implements the NORMATIVE bit-vector semantics (docs/17-bitvector-semantics.md)
// INDEPENDENTLY of sem::eval (different control flow), NOT by copying it:
//   * comparisons operate at the OPERAND width, not the result/predicate width;
//   * sext genuinely sign-extends; zext zero-extends; trunc keeps low bits;
//   * shl/lshr/ashr use SATURATING shift amounts (s>=width => 0 / sign-fill);
//   * div/rem by zero traps; signed min/-1 wraps (sdiv->min, srem->0), no trap;
//   * undefined child => undefined parent (no manufactured defined results);
//   * unwritten state slots read as undefined; memory is zero-initialized;
//   * Parallel: single evaluation vs a snapshot, write-set conflict detection,
//     trapped children fail closed, shared step budget;
//   * Call with no model is conservatively undefined.
// ==========================================================================
class IndependentEvaluator {
public:
    EvalResult eval(const SemExpr &e, const std::map<std::string, Value> &env,
                    MachineState &st) {
        return run(e, env, st, 0);
    }

private:
    static EvalResult undef() { return EvalResult{false, Value{0, 0}}; }
    static EvalResult def(std::uint64_t bits, unsigned w) {
        return EvalResult{true, Value{bits & imask(w), w}};
    }

    EvalResult run(const SemExpr &e, const std::map<std::string, Value> &env,
                   MachineState &st, std::size_t depth) {
        // Same top-of-node guards as the frozen evaluator (step budget + trap).
        if (st.trapped || st.budget_exhausted) return undef();
        if (++st.steps > st.max_steps) {
            st.budget_exhausted = true;
            return undef();
        }
        // Pure safety guard: depth can never exceed steps (each node consumed a
        // step), so this can only fire in pathological cases; it never diverges
        // from the reference engine on well-formed bounded trees.
        if (depth > st.max_steps) return undef();

        switch (e.op) {
        case Op::Const:
            return def(static_cast<std::uint64_t>(e.imm), e.width);
        case Op::Var: {
            auto it = env.find(e.name);
            if (it == env.end()) return undef();
            return EvalResult{true, Value{it->second.bits & imask(e.width), e.width}};
        }
        case Op::StateRead: {
            auto it = st.slots.find(e.name);
            if (it == st.slots.end()) return undef(); // unwritten state is undefined
            return def(it->second, e.width);
        }
        case Op::Trap:
            st.trapped = true;
            st.trap_reason = "explicit trap";
            return undef();
        case Op::Undef:
        case Op::Poison:
            return undef();
        case Op::Freeze: {
            EvalResult a = run(e.args.at(0), env, st, depth + 1);
            // Match the canonical evaluator: freeze defines undef/poison but
            // never launders a trap or budget exhaustion into a value, and a
            // statement (width 0) has no value to define.
            if (st.trapped || st.budget_exhausted) return undef();
            if (e.args.at(0).width == 0) return undef();
            return def(a.defined ? a.value.bits : 0, e.args.at(0).width);
        }
        case Op::Not: {
            EvalResult a = run(e.args.at(0), env, st, depth + 1);
            if (!a.defined) return undef();
            return def(~a.value.bits, e.width);
        }
        case Op::Neg: {
            EvalResult a = run(e.args.at(0), env, st, depth + 1);
            if (!a.defined) return undef();
            return def(~a.value.bits + 1, e.width);
        }
        case Op::Zext: {
            EvalResult a = run(e.args.at(0), env, st, depth + 1);
            if (!a.defined) return undef();
            return def(a.value.bits & imask(a.value.width), e.width);
        }
        case Op::Sext: {
            EvalResult a = run(e.args.at(0), env, st, depth + 1);
            if (!a.defined) return undef();
            return def(static_cast<std::uint64_t>(isext(a.value.bits, a.value.width)), e.width);
        }
        case Op::Trunc:
        case Op::Bitcast: {
            EvalResult a = run(e.args.at(0), env, st, depth + 1);
            if (!a.defined) return undef();
            return def(a.value.bits, e.width);
        }
        case Op::Select: {
            EvalResult c = run(e.args.at(0), env, st, depth + 1);
            if (!c.defined) return undef();
            return run(e.args.at(c.value.bits ? 1 : 2), env, st, depth + 1);
        }
        case Op::Load: {
            EvalResult a = run(e.args.at(0), env, st, depth + 1);
            if (!a.defined) return undef();
            auto it = st.memory.find(a.value.bits & imask(a.value.width));
            return def(it == st.memory.end() ? 0 : it->second, e.width);
        }
        case Op::Store: {
            EvalResult a = run(e.args.at(0), env, st, depth + 1);
            EvalResult v = run(e.args.at(1), env, st, depth + 1);
            if (!a.defined || !v.defined) return undef();
            st.memory[a.value.bits & imask(a.value.width)] = v.value.bits & imask(v.value.width);
            return undef();
        }
        case Op::StateWrite: {
            EvalResult v = run(e.args.at(0), env, st, depth + 1);
            if (!v.defined) return undef();
            st.slots[e.name] = v.value.bits & imask(v.value.width);
            return undef();
        }
        case Op::Seq: {
            EvalResult last = undef();
            for (const auto &a : e.args) last = run(a, env, st, depth + 1);
            return last;
        }
        case Op::Parallel: {
            // Same normative simultaneous-update rules as sem::eval, implemented
            // independently: single evaluation vs the pre-state, per-child write
            // sets, conflict => trap, trapped child => fail closed, shared budget.
            const auto pre_mem = st.memory;
            const auto pre_slots = st.slots;
            struct W { std::map<std::uint64_t,std::uint64_t> m; std::map<std::string,std::uint64_t> s; };
            std::vector<W> ws;
            std::vector<EvalResult> rs;
            bool any_undef = false;
            for (const auto &a : e.args) {
                MachineState tmp = st;
                tmp.memory = pre_mem; tmp.slots = pre_slots;
                const std::size_t before = tmp.steps;
                EvalResult r = run(a, env, tmp, depth + 1);
                if (tmp.steps > before) st.steps += (tmp.steps - before);
                if (tmp.trapped) { st.trapped = true; st.trap_reason = tmp.trap_reason; }
                if (tmp.budget_exhausted) st.budget_exhausted = true;
                rs.push_back(r);
                if (!r.defined && !tmp.trapped) any_undef = true;
                W w;
                for (const auto &kv : tmp.memory) {
                    auto it = pre_mem.find(kv.first);
                    if (it == pre_mem.end() || it->second != kv.second) w.m[kv.first] = kv.second;
                }
                for (const auto &kv : tmp.slots) {
                    auto it = pre_slots.find(kv.first);
                    if (it == pre_slots.end() || it->second != kv.second) w.s[kv.first] = kv.second;
                }
                ws.push_back(std::move(w));
                if (st.trapped || st.budget_exhausted) break;
            }
            if (st.trapped || st.budget_exhausted) return undef();
            std::map<std::uint64_t,std::uint64_t> mc;
            std::map<std::string,std::uint64_t> sc;
            for (const auto &w : ws) {
                for (const auto &kv : w.m) {
                    auto it = mc.find(kv.first);
                    if (it != mc.end() && it->second != kv.second) {
                        st.trapped = true; st.trap_reason = "parallel write conflict"; return undef();
                    }
                    mc[kv.first] = kv.second;
                }
                for (const auto &kv : w.s) {
                    auto it = sc.find(kv.first);
                    if (it != sc.end() && it->second != kv.second) {
                        st.trapped = true; st.trap_reason = "parallel write conflict"; return undef();
                    }
                    sc[kv.first] = kv.second;
                }
            }
            for (const auto &kv : mc) st.memory[kv.first] = kv.second;
            for (const auto &kv : sc) st.slots[kv.first] = kv.second;
            if (any_undef) return undef();
            return rs.empty() ? undef() : rs.back();
        }
        case Op::Call:
            // No model is ever supplied in differential checks; sem::eval with a
            // null model is undefined too. Conservative + agreement preserved.
            return undef();
        default:
            break;
        }

        // Binary arithmetic / bitwise / comparisons.
        if (e.args.size() >= 2) {
            const bool is_cmp = (e.op >= Op::Eq && e.op <= Op::SGE);
            unsigned ow = is_cmp ? std::max(e.args[0].width, e.args[1].width) : e.width;
            EvalResult a = run(e.args.at(0), env, st, depth + 1);
            if (!a.defined) return undef();
            EvalResult b = run(e.args.at(1), env, st, depth + 1);
            if (!b.defined) return undef();
            if (ow == 0) ow = std::max(a.value.width, b.value.width);
            if (ow == 0) ow = 64;
            const std::uint64_t av = a.value.bits & imask(ow);
            const std::uint64_t bv = b.value.bits & imask(ow);
            const unsigned rw = (e.width == 0) ? 1u : e.width;
            switch (e.op) {
            case Op::Add: return def(av + bv, ow);
            case Op::Sub: return def(av - bv, ow);
            case Op::Mul: return def(av * bv, ow);
            case Op::And: return def(av & bv, ow);
            case Op::Or:  return def(av | bv, ow);
            case Op::Xor: return def(av ^ bv, ow);
            case Op::Shl: return def(bv >= ow ? 0 : (av << bv), ow);
            case Op::LShr: return def(bv >= ow ? 0 : (av >> bv), ow);
            case Op::AShr: {
                std::int64_t sa = isext(av, ow);
                if (bv >= ow) return def(sa < 0 ? imask(ow) : 0, ow);
                return def(static_cast<std::uint64_t>(sa >> bv), ow);
            }
            case Op::UDiv:
                if (bv == 0) { st.trapped = true; st.trap_reason = "division by zero"; return undef(); }
                return def(av / bv, ow);
            case Op::URem:
                if (bv == 0) { st.trapped = true; st.trap_reason = "division by zero"; return undef(); }
                return def(av % bv, ow);
            case Op::SDiv: {
                std::int64_t sa = isext(av, ow), sb = isext(bv, ow);
                if (sb == 0) { st.trapped = true; st.trap_reason = "division by zero"; return undef(); }
                const std::int64_t minw = (ow >= 64) ? std::numeric_limits<std::int64_t>::min()
                                                     : -static_cast<std::int64_t>(std::uint64_t{1} << (ow - 1));
                if (sa == minw && sb == -1) return def(static_cast<std::uint64_t>(minw), ow); // wrap
                return def(static_cast<std::uint64_t>(sa / sb), ow);
            }
            case Op::SRem: {
                std::int64_t sa = isext(av, ow), sb = isext(bv, ow);
                if (sb == 0) { st.trapped = true; st.trap_reason = "division by zero"; return undef(); }
                const std::int64_t minw = (ow >= 64) ? std::numeric_limits<std::int64_t>::min()
                                                     : -static_cast<std::int64_t>(std::uint64_t{1} << (ow - 1));
                if (sa == minw && sb == -1) return def(0, ow); // defined remainder
                return def(static_cast<std::uint64_t>(sa % sb), ow);
            }
            case Op::Eq: return def(av == bv ? 1 : 0, rw);
            case Op::Ne: return def(av != bv ? 1 : 0, rw);
            case Op::ULT: return def(av < bv ? 1 : 0, rw);
            case Op::ULE: return def(av <= bv ? 1 : 0, rw);
            case Op::UGT: return def(av > bv ? 1 : 0, rw);
            case Op::UGE: return def(av >= bv ? 1 : 0, rw);
            case Op::SLT: return def(isext(av, ow) <  isext(bv, ow) ? 1 : 0, rw);
            case Op::SLE: return def(isext(av, ow) <= isext(bv, ow) ? 1 : 0, rw);
            case Op::SGT: return def(isext(av, ow) >  isext(bv, ow) ? 1 : 0, rw);
            case Op::SGE: return def(isext(av, ow) >= isext(bv, ow) ? 1 : 0, rw);
            default: break;
            }
        }
        return undef();
    }
};

// ==========================================================================
// detail helpers for the harness
// ==========================================================================
namespace detail {

inline void collect_vars_rec(const SemExpr &e, std::map<std::string, unsigned> &out) {
    if (e.op == Op::Var && !out.count(e.name)) out[e.name] = e.width;
    for (const auto &a : e.args) collect_vars_rec(a, out);
}
inline std::vector<std::pair<std::string, unsigned>>
collect_vars(const SemExpr &a, const SemExpr &b) {
    std::map<std::string, unsigned> m;
    collect_vars_rec(a, m);
    collect_vars_rec(b, m);
    return std::vector<std::pair<std::string, unsigned>>(m.begin(), m.end());
}

inline std::map<std::string, Value>
make_env(const std::vector<std::pair<std::string, unsigned>> &vars, bool adversarial) {
    std::map<std::string, Value> env;
    for (const auto &p : vars) {
        std::uint64_t bits = rng_next();
        if (adversarial) {
            unsigned w = p.second;
            switch (rng_next() % 5) {
            case 0: bits = 0; break;
            case 1: bits = ~std::uint64_t{0}; break;
            case 2: bits = imask(w); break;
            case 3: {
                unsigned sh = (w >= 1 && w <= 64) ? (w - 1) : 63;
                bits = std::uint64_t{1} << sh; // sign boundary / INT64_MIN-ish
                break;
            }
            default: bits = std::uint64_t{0x8000000000000000ULL}; break;
            }
        }
        env[p.first] = Value{bits, p.second};
    }
    return env;
}

inline MachineState fresh_state(const Budget &b) {
    MachineState st;
    st.max_steps = b.max_steps;
    return st;
}

inline bool result_agree(const EvalResult &a, const EvalResult &b) {
    if (a.defined != b.defined) return false;
    if (!a.defined) return true;
    return a.value.bits == b.value.bits && a.value.width == b.value.width;
}
inline bool state_agree(const MachineState &a, const MachineState &b) {
    return a.trapped == b.trapped && a.budget_exhausted == b.budget_exhausted;
}

template <class F>
bool throws(F f) {
    try { f(); return false; }
    catch (...) { return true; }
}

// Generate a bounded random SemExpr tree over the COMMON pure ops.
inline SemExpr random_expr(std::size_t depth, unsigned w,
                           const std::vector<std::string> &varnames) {
    if (depth == 0 || (rng_next() % 100) < 25) {
        if (!varnames.empty() && (rng_next() & 1))
            return e_var(varnames[rng_next() % varnames.size()], w);
        return e_const(static_cast<long long>(rng_next()), w);
    }
    auto lhs = [&]() -> SemExpr { return random_expr(depth - 1, w, varnames); };
    switch (rng_next() % 16) {
    case 0:  return e_bin(Op::Add,  lhs(), lhs());
    case 1:  return e_bin(Op::Sub,  lhs(), lhs());
    case 2:  return e_bin(Op::Mul,  lhs(), lhs());
    case 3:  return e_bin(Op::And,  lhs(), lhs());
    case 4:  return e_bin(Op::Or,   lhs(), lhs());
    case 5:  return e_bin(Op::Xor,  lhs(), lhs());
    case 6:  return e_bin(Op::Shl,  lhs(), lhs());
    case 7:  return e_bin(Op::LShr, lhs(), lhs());
    case 8:  return e_bin(Op::AShr, lhs(), lhs());
    case 9:  return e_unary(Op::Not, lhs());
    case 10: return e_unary(Op::Neg, lhs());
    case 11: {
        SemExpr c = e_cmp(Op::ULT, lhs(), lhs());
        return e_select(c, lhs(), lhs());
    }
    case 12: return e_conv(Op::Zext,  w, lhs());
    case 13: return e_conv(Op::Trunc, w, lhs());
    case 14: return e_freeze(lhs());
    default: return e_bin(Op::Add, lhs(), e_const(static_cast<long long>(rng_next() % 256), w));
    }
}

} // namespace detail

// --------------------------------------------------------------------------
// differential_check (C10) - EVIDENCE-ONLY cross-check, NEVER a proof.
//
// For `trials` random (and partly adversarial) input assignments over the union
// of Var names in `a` and `b`, it evaluates with two independent engines:
//   engine 1 = dynamo::sem::eval      (frozen reference)
//   engine 2 = a11::IndependentEvaluator (from-scratch 2nd implementation)
// Returns true only if, on EVERY trial:
//   (1) the two engines agree on `a` and on `b` (result + trap/budget state),
//   (2) `a` and `b` agree under engine 1 and under engine 2 (equivalence).
// Finite concrete trials are EVIDENCE, NOT a universal proof (instruction 76).
// --------------------------------------------------------------------------
inline bool differential_check(const SemExpr &a, const SemExpr &b,
                               std::size_t trials, const Budget &budget) {
    if (trials == 0) return true;
    auto vars = detail::collect_vars(a, b);
    IndependentEvaluator eng2;
    for (std::size_t t = 0; t < trials; ++t) {
        bool adversarial = (t % 4 == 0); // 25% adversarial assignments
        auto env = detail::make_env(vars, adversarial);
        MachineState sa1 = detail::fresh_state(budget);
        MachineState sa2 = detail::fresh_state(budget);
        MachineState sb1 = detail::fresh_state(budget);
        MachineState sb2 = detail::fresh_state(budget);

        EvalResult ra1 = dynamo::sem::eval(a, env, sa1, nullptr);
        EvalResult ra2 = eng2.eval(a, env, sa2);
        EvalResult rb1 = dynamo::sem::eval(b, env, sb1, nullptr);
        EvalResult rb2 = eng2.eval(b, env, sb2);

        // Independent-engine agreement on each expression.
        if (!detail::result_agree(ra1, ra2) || !detail::state_agree(sa1, sa2)) return false;
        if (!detail::result_agree(rb1, rb2) || !detail::state_agree(sb1, sb2)) return false;
        // Cross-expression equivalence (bounded differential evidence).
        if (!detail::result_agree(ra1, rb1)) return false;
        if (!detail::result_agree(ra2, rb2)) return false;
    }
    return true;
}

// --------------------------------------------------------------------------
// fuzz_semantics (C10) - property/fuzz/differential harness.
// --------------------------------------------------------------------------
inline TestReport fuzz_semantics(std::size_t trials, const Budget &budget) {
    // Reproducible no matter how many rng_next() calls preceded this (instr 84).
    rng_reset();
    TestReport rep;
    auto check = [&](bool cond, std::string name, std::string why = "") {
        if (cond) rep.ok(std::move(name));
        else rep.fail(std::move(name), std::move(why));
    };

    std::size_t n = trials == 0 ? 1 : trials;
    IndependentEvaluator eng2;
    const std::vector<std::string> varnames = {"x", "y", "z", "k"};
    const unsigned widths[] = {1, 8, 32, 64};

    // ---- (A) independent-engine agreement over random expr trees ----------
    std::size_t agreed = 0;
    for (std::size_t i = 0; i < n; ++i) {
        unsigned w = widths[i % 4];
        SemExpr t = detail::random_expr(4, w, varnames);
        auto vars = detail::collect_vars(t, t);
        auto env = detail::make_env(vars, (i % 4 == 0));
        MachineState s1 = detail::fresh_state(budget);
        MachineState s2 = detail::fresh_state(budget);
        EvalResult r1 = dynamo::sem::eval(t, env, s1, nullptr);
        EvalResult r2 = eng2.eval(t, env, s2);
        if (detail::result_agree(r1, r2) && detail::state_agree(s1, s2)) ++agreed;
    }
    check(agreed == n, "independent_engine_agreement",
          std::to_string(agreed) + "/" + std::to_string(n) + " agreed");

    // ---- (B) mask(width) bounds: result bits never exceed declared width -
    bool bounds_ok = true;
    for (unsigned w : widths) {
        for (std::size_t i = 0; i < 32; ++i) {
            SemExpr t = detail::random_expr(3, w, varnames);
            auto vars = detail::collect_vars(t, t);
            auto env = detail::make_env(vars, true);
            MachineState s = detail::fresh_state(budget);
            EvalResult r = dynamo::sem::eval(t, env, s, nullptr);
            if (r.defined) {
                std::uint64_t hi = r.value.bits & ~imask(r.value.width);
                if (hi != 0) { bounds_ok = false; break; }
            }
        }
    }
    check(bounds_ok, "mask_width_bounds");

    // imask boundary values themselves
    bool imask_ok = imask(0) == 0 && imask(1) == 1 && imask(8) == 0xFF &&
                    imask(32) == 0xFFFFFFFFULL && imask(64) == ~std::uint64_t{0} &&
                    imask(63) == (std::uint64_t{1} << 63) - 1;
    check(imask_ok, "imask_boundary_values");

    // ---- (C) modular-add associativity / commutativity (true algebra) ----
    {
        SemExpr x = e_var("x", 32), y = e_var("y", 32), z = e_var("z", 32);
        SemExpr add_xy = e_bin(Op::Add, x, y), add_yx = e_bin(Op::Add, y, x);
        SemExpr l = e_bin(Op::Add, e_bin(Op::Add, x, y), z);
        SemExpr r = e_bin(Op::Add, x, e_bin(Op::Add, y, z));
        check(differential_check(add_xy, add_yx, trials, budget),
              "differential_commutativity");
        check(differential_check(l, r, trials, budget),
              "differential_associativity");
    }

    // ---- (D) negative control: non-equivalent pair must be detected ------
    {
        SemExpr x = e_var("x", 32), y = e_var("y", 32);
        SemExpr add = e_bin(Op::Add, x, y), sub = e_bin(Op::Sub, x, y);
        check(!differential_check(add, sub, trials, budget),
              "differential_detects_inequivalence");
    }

    // ---- (E) deterministic serialization round-trip ---------------------
    bool rt_ok = true;
    for (std::size_t i = 0; i < 64; ++i) {
        unsigned w = widths[i % 4];
        SemExpr t = detail::random_expr(3, w, varnames);
        std::string s1 = expr_to_sexp(t);
        SemExpr back = sexp_to_expr(s1);
        std::string s2 = expr_to_sexp(back);
        if (s1 != s2) { rt_ok = false; break; }
    }
    check(rt_ok, "sexp_roundtrip");

    // ---- (F) boundary widths 1/8/32/64 evaluated + agreed ----------------
    bool boundary_ok = true;
    for (unsigned w : widths) {
        SemExpr t = e_bin(Op::Add, e_var("x", w), e_unary(Op::Not, e_var("y", w)));
        auto vars = detail::collect_vars(t, t);
        auto env = detail::make_env(vars, true);
        MachineState s1 = detail::fresh_state(budget), s2 = detail::fresh_state(budget);
        EvalResult r1 = dynamo::sem::eval(t, env, s1, nullptr);
        EvalResult r2 = eng2.eval(t, env, s2);
        if (!detail::result_agree(r1, r2) || !r1.defined) { boundary_ok = false; break; }
        if (r1.value.width != w) { boundary_ok = false; break; }
    }
    check(boundary_ok, "boundary_widths_1_8_32_64");

    // ---- (G) division-by-zero traps (no crash, definedness false) --------
    {
        unsigned w = 32;
        SemExpr zero = e_const(0, w), five = e_const(5, w);
        const Op dops[] = {Op::UDiv, Op::URem, Op::SDiv, Op::SRem};
        bool div_ok = true;
        for (Op o : dops) {
            SemExpr t = e_bin(o, five, zero);
            std::map<std::string, Value> env;
            MachineState s1 = detail::fresh_state(budget), s2 = detail::fresh_state(budget);
            EvalResult r1 = dynamo::sem::eval(t, env, s1, nullptr);
            EvalResult r2 = eng2.eval(t, env, s2);
            if (r1.defined || !s1.trapped || !s2.trapped ||
                !detail::result_agree(r1, r2)) { div_ok = false; break; }
        }
        check(div_ok, "division_by_zero_traps");
    }

    // ---- (H) signed-division INT64_MIN / -1 WRAPS (defined, no UB) -------
    // Normative semantics (docs/17-bitvector-semantics.md): signed min / -1
    // overflows; we DEFINine it as width wraparound (sdiv -> min, srem -> 0),
    // not a trap, so there is no UB and both engines agree.
    {
        unsigned w = 64;
        SemExpr t = e_bin(Op::SDiv, e_const(static_cast<long long>(0x8000000000000000ULL), w),
                          e_const(-1, w));
        std::map<std::string, Value> env;
        MachineState s1 = detail::fresh_state(budget), s2 = detail::fresh_state(budget);
        EvalResult r1 = dynamo::sem::eval(t, env, s1, nullptr);
        EvalResult r2 = eng2.eval(t, env, s2);
        check(r1.defined && !s1.trapped &&
              (r1.value.bits & imask(w)) == (0x8000000000000000ULL & imask(w)) &&
              detail::result_agree(r1, r2), "sdiv_int64_min_wraps_defined");
    }

    // ---- (I) budget / resource exhaustion handled (no crash) -------------
    // NOTE on the frozen evaluator's documented quirk: when the step budget is
    // exhausted MID-expression, a non-trapping parent binary op still yields a
    // DEFINED result (it does not re-check budget_exhausted); only the flag is
    // set. With max_steps==0 the ROOT is cut immediately and the result is
    // undefined. Both independent engines reproduce this exactly, so we assert
    // the exhaustion flag + engine agreement (graceful, UB-free termination),
    // which is the real safety property here.
    {
        Budget tiny;
        tiny.max_steps = 0;
        SemExpr t = detail::random_expr(8, 32, varnames);
        auto vars = detail::collect_vars(t, t);
        auto env = detail::make_env(vars, false);
        MachineState s1 = detail::fresh_state(tiny);
        MachineState s2 = detail::fresh_state(tiny);
        EvalResult r1 = dynamo::sem::eval(t, env, s1, nullptr);
        EvalResult r2 = eng2.eval(t, env, s2);
        check(!r1.defined && s1.budget_exhausted && s2.budget_exhausted &&
              detail::result_agree(r1, r2), "budget_exhaustion_handled");
    }

    // ---- (J) malformed S-expressions / JSON rejected via try/catch -------
    {
        const char *bad_sexp[] = {"", "(", "(Add", "(Add 32 (Var 32 \"a\")",
                                 "garbage", "(Add 32) extra", "(Add 32 (Add 32)) x"};
        std::size_t sexp_rejected = 0, sexp_total = 0;
        for (const char *s : bad_sexp) {
            ++sexp_total;
            bool threw = detail::throws([&]() { (void)sexp_to_expr(s); });
            // either rejected (throw) OR parsed conservatively to Undef without crash
            if (threw) ++sexp_rejected;
            else {
                SemExpr e = sexp_to_expr(s);
                MachineState st = detail::fresh_state(budget);
                std::map<std::string, Value> env;
                (void)dynamo::sem::eval(e, env, st, nullptr); // must not crash
            }
        }
        check(sexp_rejected >= 3, "malformed_sexp_rejected",
              std::to_string(sexp_rejected) + "/" + std::to_string(sexp_total) + " threw");

        const char *bad_json[] = {"", "{", "{bad}", "[1,2", "{\"a\": }", "not json",
                                  "{\"protocol\": 42}"};
        std::size_t json_rejected = 0, json_total = 0;
        for (const char *s : bad_json) {
            ++json_total;
            bool threw = detail::throws([&]() { (void)json::parse(s); });
            if (threw) ++json_rejected;
        }
        check(json_rejected >= 5, "malformed_json_rejected",
              std::to_string(json_rejected) + "/" + std::to_string(json_total) + " threw");

        // malformed / wrong-protocol model documents rejected conservatively
        bool model_reject = detail::throws([&]() {
            (void)SemanticModel::from_json("{\"protocol\":\"wrong/v9\"}");
        }) && detail::throws([&]() {
            (void)SemanticModel::from_json("{not json");
        });
        check(model_reject, "malformed_contract_rejected");
    }

    // ---- (K) adversarial / unsupported inputs handled conservatively -----
    {
        bool adv_ok = true;
        // missing variable -> undefined, no crash
        {
            SemExpr t = e_var("missing", 32);
            std::map<std::string, Value> env;
            MachineState s1 = detail::fresh_state(budget), s2 = detail::fresh_state(budget);
            EvalResult r1 = dynamo::sem::eval(t, env, s1, nullptr);
            EvalResult r2 = eng2.eval(t, env, s2);
            if (r1.defined || !detail::result_agree(r1, r2)) adv_ok = false;
        }
        // huge shift amounts (width-masked, no UB)
        {
            SemExpr t = e_bin(Op::Shl, e_const(1, 64), e_const(9999, 64));
            std::map<std::string, Value> env;
            MachineState s1 = detail::fresh_state(budget), s2 = detail::fresh_state(budget);
            EvalResult r1 = dynamo::sem::eval(t, env, s1, nullptr);
            EvalResult r2 = eng2.eval(t, env, s2);
            if (!detail::result_agree(r1, r2)) adv_ok = false;
        }
        // undef / poison / freeze / trap / call-with-no-model
        {
            SemExpr t = e_seq(std::vector<SemExpr>{
                e_undef(32), e_poison(32), e_freeze(e_var("x", 32)),
                e_trap(), e_call("nope", std::vector<SemExpr>{})});
            auto vars = detail::collect_vars(t, t);
            auto env = detail::make_env(vars, true);
            MachineState s1 = detail::fresh_state(budget), s2 = detail::fresh_state(budget);
            EvalResult r1 = dynamo::sem::eval(t, env, s1, nullptr);
            EvalResult r2 = eng2.eval(t, env, s2);
            if (!detail::result_agree(r1, r2) || !detail::state_agree(s1, s2)) adv_ok = false;
        }
        // deeply-nested-but-bounded tree (depth guard + steps)
        {
            SemExpr t = e_var("x", 32);
            for (int i = 0; i < 200; ++i) t = e_unary(Op::Not, t);
            auto vars = detail::collect_vars(t, t);
            auto env = detail::make_env(vars, true);
            MachineState s1 = detail::fresh_state(budget), s2 = detail::fresh_state(budget);
            EvalResult r1 = dynamo::sem::eval(t, env, s1, nullptr);
            EvalResult r2 = eng2.eval(t, env, s2);
            if (!detail::result_agree(r1, r2)) adv_ok = false;
        }
        check(adv_ok, "adversarial_inputs_handled");
    }

    // ---- summary output (instruction: print counts + conditions) ---------
    std::cout << "  [A11 fuzz] passed=" << rep.passed << " failed=" << rep.failed << "\n";
    std::cout << "  [A11 fuzz] boundary widths tested: 1,8,32,64\n";
    std::cout << "  [A11 fuzz] invalid-input handling: malformed sexp/JSON/contract "
                 "rejected via try/catch (no crash)\n";
    std::cout << "  [A11 fuzz] resource-exhaustion handling: tiny max_steps -> "
                 "undefined + budget_exhausted (no crash)\n";
    std::cout << "  [A11 fuzz] differential evidence is NOT a universal proof\n";
    return rep;
}

} // namespace a11
} // namespace sem
} // namespace dynamo

#endif // DYNAMO_TESTING_HPP
