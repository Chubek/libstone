#ifndef DYNAMO_ABSTRACT_ANALYSIS_HPP
#define DYNAMO_ABSTRACT_ANALYSIS_HPP

// ===========================================================================
// A04 - Generic semantic analysis / abstract interpretation.
//
// The transfer functions are DERIVED STRUCTURALLY FROM THE SemExpr TREE (the
// authoritative operation semantics in <dynamo/semantic.hpp>), NOT from a
// switch on a fixed opcode catalogue. Concrete folding of constant operands is
// delegated to the canonical, UB-free, modular `dynamo::sem::eval`.
//
// The engine is sound/conservative: it NEVER claims more precision than is
// justified by the semantics. Unknown is represented as lattice Top. Incomplete
// analyses are reported as AnalysisStatus::Partial / Unknown and their facts are
// widened to Top - never a precise-but-unjustified constant.
//
// Pebble bindings (documented, NOT reimplemented here - see A04-interface.md):
//   wetstone   -> abstract domains + worklist fixpoint solver (soundness contracts)
//   weighstone -> exact interval/congruence/known-bits integer reasoning
// This isolated module provides the Dynamo composition glue + a minimal, sound,
// self-contained realisation of the three lattice operator sets (the binding
// surface). At integration the real Pebble headers back these operators.
// ===========================================================================

#include <dynamo/semantic.hpp>

// Standalone installations retain the original lattice engine. In Libstone,
// pure scalar analysis uses Wetstone automatically unless explicitly disabled.
#if !defined(DYNAMO_DISABLE_WETSTONE_ANALYSIS) && __has_include("../../../../../wetstone/integration/Dynamo.hpp")
#include "../../../../../wetstone/integration/Dynamo.hpp"
#define DYNAMO_HAS_WETSTONE_ANALYSIS 1
#endif

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace dynamo {
namespace sem {
namespace a04 {

// --------------------------------------------------------------------------
// Public types (exact C10 contract)
// --------------------------------------------------------------------------
enum class LatticeKind { Constant, Interval, KnownBits };

struct AbstractValue {
    std::string repr;
    bool top = false;
    bool bottom = false;
};

struct AnalysisResult {
    AnalysisStatus status;
    std::map<std::string, std::string> facts;
    std::size_t iterations;
};

// --------------------------------------------------------------------------
// Internal: uniform abstract-domain value
// --------------------------------------------------------------------------
namespace detail {

struct Dom {
    LatticeKind kind = LatticeKind::Constant;
    bool bottom = false;
    bool top = false;
    std::uint64_t k = 0;                 // Constant
    bool lo_ninf = false, hi_pinf = false; // Interval infinity flags
    std::int64_t lo = 0, hi = 0;         // Interval finite bounds (unsigned bit-vector values)
    unsigned width = 0;                 // KnownBits width
    std::uint64_t ones = 0, zeros = 0;  // KnownBits known-1 / known-0 masks
};

inline Dom make_bottom(LatticeKind k) { Dom d; d.kind = k; d.bottom = true; return d; }
inline Dom make_top(LatticeKind k)    { Dom d; d.kind = k; d.top = true;    return d; }

inline Dom make_const(LatticeKind k, std::uint64_t v, unsigned w) {
    Dom d; d.kind = k;
    const unsigned width = w ? w : 64;
    const std::uint64_t m = sem::mask_of(width);
    v &= m;
    switch (k) {
    case LatticeKind::Constant:
        d.k = v;
        break;
    case LatticeKind::Interval:
        // Finite interval bounds are kept in int64 (non-negative). A value that
        // cannot be represented exactly is conservatively lifted to Top.
        if (v > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
            return make_top(k);
        d.lo = d.hi = static_cast<std::int64_t>(v);
        break;
    case LatticeKind::KnownBits:
        d.width = width;
        d.ones = v & m;
        d.zeros = (~v) & m;
        break;
    }
    return d;
}

inline std::optional<std::uint64_t> is_constant(const Dom &d) {
    if (d.bottom || d.top) return std::nullopt;
    switch (d.kind) {
    case LatticeKind::Constant:
        return d.k;
    case LatticeKind::Interval:
        if (!d.lo_ninf && !d.hi_pinf && d.lo == d.hi && d.lo >= 0)
            return static_cast<std::uint64_t>(d.lo);
        return std::nullopt;
    case LatticeKind::KnownBits: {
        const std::uint64_t m = sem::mask_of(d.width);
        if ((d.ones | d.zeros) == m) return d.ones & m; // every bit known
        return std::nullopt;
    }
    }
    return std::nullopt;
}

inline std::uint64_t parse_u64(std::string_view s) {
    std::uint64_t v = 0;
    for (char c : s) { if (c < '0' || c > '9') break; v = v * 10 + (c - '0'); }
    return v;
}
inline std::int64_t parse_i64(std::string_view s) {
    bool neg = false; std::size_t i = 0;
    if (!s.empty() && (s[0] == '-' || s[0] == '+')) { neg = (s[0] == '-'); i = 1; }
    std::int64_t v = 0;
    for (; i < s.size(); ++i) { char c = s[i]; if (c < '0' || c > '9') break; v = v * 10 + (c - '0'); }
    return neg ? -v : v;
}

inline Dom decode(const AbstractValue &av, LatticeKind k) {
    Dom d; d.kind = k;
    if (av.bottom) { d.bottom = true; return d; }
    if (av.top)    { d.top = true;    return d; }
    switch (k) {
    case LatticeKind::Constant:
        d.k = parse_u64(av.repr);
        return d;
    case LatticeKind::Interval: {
        const std::string &s = av.repr;
        if (s.size() >= 2 && s.front() == '[' && s.back() == ']') {
            std::string inner = s.substr(1, s.size() - 2);
            auto comma = inner.find(',');
            std::string ls = inner.substr(0, comma);
            std::string hs = (comma == std::string::npos) ? std::string{} : inner.substr(comma + 1);
            Dom r; r.kind = k;
            if (ls == "-inf") r.lo_ninf = true; else r.lo = parse_i64(ls);
            if (hs == "+inf") r.hi_pinf = true; else r.hi = parse_i64(hs);
            if (r.lo_ninf && r.hi_pinf) return make_top(k);
            if (!r.lo_ninf && !r.hi_pinf && r.lo > r.hi) { r.bottom = true; return r; }
            return r;
        }
        return make_top(k);
    }
    case LatticeKind::KnownBits: {
        Dom r; r.kind = k;
        r.width = static_cast<unsigned>(av.repr.size());
        const std::uint64_t m = sem::mask_of(r.width);
        for (std::size_t p = 0; p < av.repr.size(); ++p) {
            int bit = static_cast<int>(r.width - 1 - p);
            std::uint64_t bitmask = (std::uint64_t{1} << bit) & m;
            char c = av.repr[p];
            if (c == '1') r.ones |= bitmask;
            else if (c == '0') r.zeros |= bitmask;
        }
        if (r.ones == 0 && r.zeros == 0) return make_top(k);
        return r;
    }
    }
    return make_top(k);
}

inline AbstractValue encode(const Dom &d) {
    AbstractValue av;
    if (d.bottom) { av.bottom = true; av.repr = "Bottom"; return av; }
    if (d.top)    { av.top = true;    av.repr = "Top";    return av; }
    switch (d.kind) {
    case LatticeKind::Constant:
        av.repr = std::to_string(d.k);
        return av;
    case LatticeKind::Interval: {
        std::string lo = d.lo_ninf ? "-inf" : std::to_string(d.lo);
        std::string hi = d.hi_pinf ? "+inf" : std::to_string(d.hi);
        av.repr = "[" + lo + "," + hi + "]";
        return av;
    }
    case LatticeKind::KnownBits: {
        const std::uint64_t m = sem::mask_of(d.width);
        std::string s;
        for (int p = static_cast<int>(d.width) - 1; p >= 0; --p) {
            std::uint64_t bit = (std::uint64_t{1} << p) & m;
            if (d.ones & bit) s += '1';
            else if (d.zeros & bit) s += '0';
            else s += '?';
        }
        if (s.find_first_not_of('?') == std::string::npos) { av.top = true; av.repr = "Top"; return av; }
        av.repr = s;
        return av;
    }
    }
    av.top = true; av.repr = "Top";
    return av;
}

inline bool dom_equal(const Dom &a, const Dom &b) {
    if (a.kind != b.kind) return false;
    if (a.bottom != b.bottom || a.top != b.top) return false;
    if (a.bottom || a.top) return true;
    switch (a.kind) {
    case LatticeKind::Constant: return a.k == b.k;
    case LatticeKind::Interval:
        return a.lo_ninf == b.lo_ninf && a.hi_pinf == b.hi_pinf &&
               a.lo == b.lo && a.hi == b.hi;
    case LatticeKind::KnownBits:
        return a.width == b.width && a.ones == b.ones && a.zeros == b.zeros;
    }
    return false;
}

inline Dom join_dom(const Dom &a, const Dom &b) {
    const LatticeKind k = a.kind;
    if (a.bottom) return b;
    if (b.bottom) return a;
    if (a.top || b.top) return make_top(k);
    switch (k) {
    case LatticeKind::Constant:
        return (a.k == b.k) ? a : make_top(k);
    case LatticeKind::Interval: {
        Dom r; r.kind = k;
        if (a.lo_ninf || b.lo_ninf) r.lo_ninf = true; else r.lo = std::min(a.lo, b.lo);
        if (a.hi_pinf || b.hi_pinf) r.hi_pinf = true; else r.hi = std::max(a.hi, b.hi);
        if (r.lo_ninf && r.hi_pinf) return make_top(k);
        if (!r.lo_ninf && !r.hi_pinf && r.lo > r.hi) return make_bottom(k);
        return r;
    }
    case LatticeKind::KnownBits: {
        if (a.width != b.width) return make_top(k);
        const std::uint64_t m = sem::mask_of(a.width);
        Dom r; r.kind = k; r.width = a.width;
        r.ones = a.ones & b.ones & m;
        r.zeros = a.zeros & b.zeros & m;
        return r;
    }
    }
    return make_top(k);
}

inline Dom widen_dom(const Dom &old, const Dom &next) {
    const LatticeKind k = old.kind;
    if (old.bottom) return next;
    if (next.bottom) return old;
    if (old.top || next.top) return make_top(k);
    switch (k) {
    case LatticeKind::Constant:
        return (old.k == next.k) ? old : make_top(k);
    case LatticeKind::Interval: {
        Dom r; r.kind = k;
        const bool next_below = next.lo_ninf ||
            (!old.lo_ninf && !next.lo_ninf && next.lo < old.lo);
        const bool next_above = next.hi_pinf ||
            (!old.hi_pinf && !next.hi_pinf && next.hi > old.hi);
        if (old.lo_ninf || next_below) r.lo_ninf = true; else r.lo = old.lo;
        if (old.hi_pinf || next_above) r.hi_pinf = true; else r.hi = old.hi;
        if (r.lo_ninf && r.hi_pinf) return make_top(k);
        return r;
    }
    case LatticeKind::KnownBits:
        if (old.width != next.width || old.ones != next.ones || old.zeros != next.zeros)
            return make_top(k);
        return old;
    }
    return make_top(k);
}

// Finite interval addition: sound only when no modular wrap can occur.
inline Dom interval_add(const Dom &a, const Dom &b, unsigned width) {
    const LatticeKind k = a.kind;
    if (a.top || b.top || a.bottom || b.bottom) return make_top(k);
    if (a.lo_ninf || a.hi_pinf || b.lo_ninf || b.hi_pinf) return make_top(k);
    if (width == 0 || width >= 63) return make_top(k); // not representable / conservative
    const std::uint64_t m = sem::mask_of(width);
    const std::uint64_t alo = static_cast<std::uint64_t>(a.lo > 0 ? a.lo : 0);
    const std::uint64_t ahi = static_cast<std::uint64_t>(a.hi > 0 ? a.hi : 0);
    const std::uint64_t blo = static_cast<std::uint64_t>(b.lo > 0 ? b.lo : 0);
    const std::uint64_t bhi = static_cast<std::uint64_t>(b.hi > 0 ? b.hi : 0);
    const std::uint64_t lo = alo + blo;
    const std::uint64_t hi = ahi + bhi;
    if (hi < ahi || hi > m) return make_top(k); // overflow / modular wrap
    if (lo > hi) return make_top(k);
    Dom r; r.kind = k;
    r.lo = static_cast<std::int64_t>(lo);
    r.hi = static_cast<std::int64_t>(hi);
    return r;
}

// Sound known-bits rules for bitwise operators.
inline Dom kb_bin(Op op, const Dom &a, const Dom &b) {
    const LatticeKind k = a.kind;
    if (a.top || b.top || a.bottom || b.bottom) return make_top(k);
    if (a.width != b.width) return make_top(k);
    const std::uint64_t m = sem::mask_of(a.width);
    Dom r; r.kind = k; r.width = a.width;
    switch (op) {
    case Op::And: r.ones = a.ones & b.ones; r.zeros = a.zeros | b.zeros; break;
    case Op::Or:  r.ones = a.ones | b.ones; r.zeros = a.zeros & b.zeros; break;
    case Op::Xor:
        r.ones = (a.ones & b.zeros) | (a.zeros & b.ones);
        r.zeros = (a.ones & b.ones) | (a.zeros & b.zeros);
        break;
    default: return make_top(k);
    }
    r.ones &= m; r.zeros &= m;
    return r;
}

inline Dom kb_shift_left(const Dom &a, std::uint64_t sh) {
    const LatticeKind k = a.kind;
    if (a.top || a.bottom) return make_top(k);
    if (sh >= a.width) return make_const(k, 0, a.width); // all-zero known bits
    const std::uint64_t m = sem::mask_of(a.width);
    Dom r; r.kind = k; r.width = a.width;
    r.ones = (a.ones << sh) & m;
    r.zeros = ((a.zeros << sh) | ((std::uint64_t{1} << sh) - 1)) & m;
    return r;
}

// --------------------------------------------------------------------------
// Concrete folding via the canonical UB-free evaluator.
// --------------------------------------------------------------------------
struct Ctx {
    LatticeKind kind = LatticeKind::Constant;
    std::size_t steps = 0;
    std::size_t max_steps = std::numeric_limits<std::size_t>::max();
    bool exhausted = false;
};

inline Dom fold_binary(const SemExpr &e, std::uint64_t a, std::uint64_t b, Ctx &ctx) {
    SemExpr probe = e;
    probe.args[0] = sem::e_const(static_cast<long long>(a), e.args[0].width);
    probe.args[1] = sem::e_const(static_cast<long long>(b), e.args[1].width);
    sem::MachineState st; st.max_steps = 1000000;
    auto r = sem::eval(probe, {}, st, nullptr, 0);
    if (!r.defined) return make_top(ctx.kind); // trap (e.g. division by zero) -> unknown
    return make_const(ctx.kind, r.value.bits, r.value.width ? r.value.width : e.width);
}
inline Dom fold_unary(const SemExpr &e, std::uint64_t a, Ctx &ctx) {
    SemExpr probe = e;
    probe.args[0] = sem::e_const(static_cast<long long>(a), e.args[0].width);
    sem::MachineState st; st.max_steps = 1000000;
    auto r = sem::eval(probe, {}, st, nullptr, 0);
    if (!r.defined) return make_top(ctx.kind);
    return make_const(ctx.kind, r.value.bits, r.value.width ? r.value.width : e.width);
}

// --------------------------------------------------------------------------
// The generic abstract evaluator: walks the SemExpr tree. State writes are
// threaded into `env` (a per-iteration copy) to support dependency-driven
// fixed-point iteration over Seq / Parallel / StateRead / StateWrite.
// --------------------------------------------------------------------------
inline Dom aeval(const SemExpr &e, std::map<std::string, Dom> &env, Ctx &ctx) {
    const LatticeKind k = ctx.kind;
    if (ctx.exhausted) return make_top(k);
    if (++ctx.steps > ctx.max_steps) { ctx.exhausted = true; return make_top(k); }

    switch (e.op) {
    case Op::Const:
        return make_const(k, static_cast<std::uint64_t>(e.imm), e.width);
    case Op::Var: {
        auto it = env.find(e.name);
        return it == env.end() ? make_top(k) : it->second; // unknown var -> Top
    }
    case Op::StateRead: {
        auto it = env.find(e.name);
        return it == env.end() ? make_const(k, 0, e.width) : it->second; // sem::eval default 0
    }
    case Op::StateWrite: {
        Dom v = aeval(e.args.at(0), env, ctx);
        env[e.name] = v;             // thread write for subsequent reads
        return make_bottom(k);       // statement: no value
    }
    case Op::Seq: {
        Dom last = make_bottom(k);
        for (const auto &a : e.args) last = aeval(a, env, ctx);
        return last;
    }
    case Op::Parallel: {
        // Evaluate RHS against the pre-update snapshot, then join the writes.
        std::map<std::string, Dom> snap = env;
        std::vector<Dom> rs;
        std::map<std::string, Dom> pending;
        for (const auto &a : e.args) {
            std::map<std::string, Dom> local = snap;
            rs.push_back(aeval(a, local, ctx));
            for (const auto &kv : local) {
                auto pit = snap.find(kv.first);
                if (pit == snap.end() || !dom_equal(kv.second, pit->second)) {
                    auto jt = pending.find(kv.first);
                    pending[kv.first] = (jt == pending.end())
                        ? kv.second : join_dom(jt->second, kv.second);
                }
            }
        }
        for (const auto &kv : pending) {
            auto it = env.find(kv.first);
            env[kv.first] = (it == env.end()) ? kv.second : join_dom(it->second, kv.second);
        }
        return rs.empty() ? make_bottom(k) : rs.back();
    }
    case Op::Not: {
        Dom a = aeval(e.args.at(0), env, ctx);
        if (auto c = is_constant(a)) return fold_unary(e, *c, ctx);
        if (k == LatticeKind::KnownBits && !a.top && !a.bottom) {
            Dom r = a; r.ones = a.zeros; r.zeros = a.ones; return r;
        }
        return make_top(k);
    }
    case Op::Neg: {
        Dom a = aeval(e.args.at(0), env, ctx);
        if (auto c = is_constant(a)) return fold_unary(e, *c, ctx);
        return make_top(k);
    }
    case Op::Select: {
        Dom c = aeval(e.args.at(0), env, ctx);
        Dom t = aeval(e.args.at(1), env, ctx);
        Dom f = aeval(e.args.at(2), env, ctx);
        if (auto cc = is_constant(c)) return (*cc & 1ULL) ? t : f;
        return join_dom(t, f); // conservative hull of both branches
    }
    case Op::Zext: case Op::Sext: case Op::Trunc: case Op::Bitcast: {
        Dom a = aeval(e.args.at(0), env, ctx);
        if (auto c = is_constant(a)) return fold_unary(e, *c, ctx);
        return make_top(k);
    }
    case Op::Load:
        return make_top(k); // memory not tracked -> unknown
    case Op::Store:
        aeval(e.args.at(0), env, ctx);
        aeval(e.args.at(1), env, ctx);
        return make_bottom(k);
    case Op::Trap: case Op::Undef: case Op::Poison:
        return make_bottom(k);
    case Op::Freeze:
        aeval(e.args.at(0), env, ctx);
        return make_top(k); // definedness not tracked
    case Op::Call: {
        for (const auto &a : e.args) aeval(a, env, ctx);
        return make_top(k); // external semantics unknown
    }
    default:
        break; // binary arithmetic / bitwise / comparisons / shifts / division
    }

    // Binary nodes (arithmetic, bitwise, shifts, division, comparisons).
    if (e.args.size() >= 2) {
        Dom a = aeval(e.args.at(0), env, ctx);
        Dom b = aeval(e.args.at(1), env, ctx);
        auto ca = is_constant(a), cb = is_constant(b);
        if (ca && cb) return fold_binary(e, *ca, *cb, ctx); // derive from semantics via sem::eval
        switch (k) {
        case LatticeKind::Interval:
            if (e.op == Op::Add) return interval_add(a, b, e.width);
            return make_top(k);
        case LatticeKind::KnownBits:
            if (e.op == Op::And || e.op == Op::Or || e.op == Op::Xor)
                return kb_bin(e.op, a, b);
            if (e.op == Op::Shl && cb) return kb_shift_left(a, *cb);
            return make_top(k);
        case LatticeKind::Constant:
        default:
            return make_top(k);
        }
    }
    return make_top(k);
}

// --------------------------------------------------------------------------
// Dependency info + bounded widening fixed-point engine
// --------------------------------------------------------------------------
inline std::size_t count_nodes(const SemExpr &e) {
    std::size_t n = 1;
    for (const auto &a : e.args) n += count_nodes(a);
    return n;
}
inline void collect_names(const SemExpr &e,
                          std::map<std::string, unsigned> &vars,
                          std::map<std::string, unsigned> &slots) {
    if (e.op == Op::Var) vars[e.name] = e.width;
    else if (e.op == Op::StateRead) { if (!slots.count(e.name)) slots[e.name] = e.width; }
    else if (e.op == Op::StateWrite) {
        if (!slots.count(e.name)) slots[e.name] = e.args.empty() ? 32 : e.args[0].width;
    }
    for (const auto &a : e.args) collect_names(a, vars, slots);
}

struct FixpointOutcome {
    bool converged = false;
    bool exhausted = false;
    std::size_t iterations = 0;
    Dom result;
    std::map<std::string, Dom> env;
};

#if defined(DYNAMO_HAS_WETSTONE_ANALYSIS)
// Only pure scalar trees may use this route. State, memory, calls, and
// effectful nodes still go through the native fixpoint evaluator.
struct WetstoneTransfer {Dom result;bool complete;};
inline std::optional<WetstoneTransfer> wetstone_transfer(
    const SemExpr &root, LatticeKind k, const std::map<std::string, Dom> &env,
    const Budget &budget) {
    using A = wetstone::ai::TypedInt;
    std::map<std::string, A> inputs;
    std::size_t remaining = std::min(budget.max_steps,budget.max_nodes);
    // Iterative validation avoids recursive traversal of untrusted trees
    // before applying the depth and node budgets.
    std::vector<std::pair<const SemExpr*,std::size_t>> todo{{&root,0}};
    while(!todo.empty()){
        auto [e,depth]=todo.back();todo.pop_back();
        if(!remaining||depth>budget.max_depth||depth>128)
            return WetstoneTransfer{make_top(k),false};
        --remaining;
        if(!e->width||e->width>64)return std::nullopt;
        switch(e->op){
        case Op::Const:case Op::Var:case Op::Add:case Op::Sub:case Op::Mul:
        case Op::And:case Op::Or:case Op::Xor:case Op::Shl:case Op::LShr:
        case Op::AShr:case Op::UDiv:case Op::URem:case Op::SDiv:case Op::SRem:
        case Op::Not:case Op::Neg:case Op::Eq:case Op::Ne:case Op::ULT:case Op::ULE:
        case Op::UGT:case Op::UGE:case Op::SLT:case Op::SLE:case Op::SGT:case Op::SGE:
        case Op::Select:case Op::Zext:case Op::Sext:case Op::Trunc:case Op::Bitcast:break;
        default:return std::nullopt;
        }
        if(e->op==Op::Var){
            auto value=A::top(e->width);
            if(auto it=env.find(e->name);it!=env.end()){
                const auto& d=it->second;
                if(d.bottom)value=A::bottom(e->width);
                else if(auto c=is_constant(d))value=A::point(*c,e->width);
                else if(!d.top&&k==LatticeKind::Interval&&
                    !d.lo_ninf&&!d.hi_pinf&&d.lo>=0&&d.hi>=d.lo&&
                    static_cast<std::uint64_t>(d.hi)<=sem::mask_of(e->width)){
                    value.range.low=static_cast<std::uint64_t>(d.lo);
                    value.range.high=static_cast<std::uint64_t>(d.hi);value.reduce();
                }else if(!d.top&&k==LatticeKind::KnownBits&&d.width==e->width){
                    value=A::from_bits({e->width,d.zeros,d.ones,false});
                }
            }
            auto [it,inserted]=inputs.emplace(e->name,value);
            if(!inserted&&it->second.width!=value.width)return std::nullopt;
        }
        for(const auto& child:e->args)todo.emplace_back(&child,depth+1);
    }
    const auto a=wetstone::integration::dynamo_adapter::analyze(root,inputs,
        std::min(budget.max_steps,budget.max_nodes));
    if(!a.complete||a.may_trap)return WetstoneTransfer{make_top(k),false};
    if(a.value.is_bottom())return WetstoneTransfer{make_bottom(k),true};
    if(a.value.is_top())return WetstoneTransfer{make_top(k),true};
    if(a.value.range.low==a.value.range.high)
        return WetstoneTransfer{make_const(k,a.value.range.low,a.value.width),true};
    Dom d=make_top(k);
    if(k==LatticeKind::Interval&&a.value.range.high<=static_cast<std::uint64_t>(INT64_MAX)){
        d.top=false;d.lo=static_cast<std::int64_t>(a.value.range.low);
        d.hi=static_cast<std::int64_t>(a.value.range.high);
    }else if(k==LatticeKind::KnownBits&&(a.value.bits.zero||a.value.bits.one)){
        d.top=false;d.width=a.value.width;d.zeros=a.value.bits.zero;d.ones=a.value.bits.one;
    }
    return WetstoneTransfer{d,true};
}
#endif

inline FixpointOutcome run_fixpoint(const SemExpr &root, LatticeKind k, const Budget &b,
                                    std::map<std::string, Dom> init_env) {
    FixpointOutcome out;
#if defined(DYNAMO_HAS_WETSTONE_ANALYSIS)
    if(auto w=wetstone_transfer(root,k,init_env,b)){
        out.converged=w->complete;out.exhausted=!w->complete;
        out.iterations=w->complete?1:0;out.result=w->result;out.env=std::move(init_env);
        return out;
    }
#endif
    // Deterministic node budget (checked once).
    if (count_nodes(root) > b.max_nodes) {
        out.exhausted = true; out.result = make_top(k); out.env = init_env;
        return out;
    }
    std::map<std::string, unsigned> vars, slots;
    collect_names(root, vars, slots);
    for (const auto &kv : slots) {
        if (!init_env.count(kv.first))
            init_env[kv.first] = make_const(k, 0, kv.second ? kv.second : 32);
    }

    const std::size_t kWidenDelay = 2;
    const std::size_t kMaxIterations = 4096; // deterministic guard
    Ctx ctx; ctx.kind = k; ctx.max_steps = b.max_steps;
    std::map<std::string, Dom> env = init_env;
    Dom last_result = make_bottom(k);
    bool changed = true;
    std::size_t iter = 0;

    while (changed && !ctx.exhausted && iter < kMaxIterations) {
        std::map<std::string, Dom> work = env; // per-iteration copy
        Dom r = aeval(root, work, ctx);        // threads StateWrite into `work`
        if (ctx.exhausted) break;
        last_result = r;

        std::map<std::string, Dom> next = env;
        changed = false;
        for (const auto &kv : work) {
            auto it = env.find(kv.first);
            Dom old = (it == env.end()) ? make_bottom(k) : it->second;
            Dom merged = (iter >= kWidenDelay) ? widen_dom(old, kv.second)
                                                : join_dom(old, kv.second);
            if (it == env.end() || !dom_equal(it->second, merged)) changed = true;
            next[kv.first] = merged;
        }
        env = std::move(next);
        out.iterations = ++iter;
    }

    out.converged = !ctx.exhausted && !changed;
    out.exhausted = ctx.exhausted || (iter >= kMaxIterations && changed);
    if (out.exhausted) out.converged = false;
    out.env = env;
    out.result = out.exhausted ? make_top(k) : last_result;
    return out;
}

} // namespace detail

// --------------------------------------------------------------------------
// Public API
// --------------------------------------------------------------------------
inline AbstractValue join(const AbstractValue &a, const AbstractValue &b, LatticeKind k) {
    return detail::encode(detail::join_dom(detail::decode(a, k), detail::decode(b, k)));
}
inline AbstractValue widen(const AbstractValue &a, const AbstractValue &b, LatticeKind k) {
    return detail::encode(detail::widen_dom(detail::decode(a, k), detail::decode(b, k)));
}
inline AbstractValue abstract_constant(const Value &v, unsigned width, LatticeKind k) {
    return detail::encode(detail::make_const(k, v.bits, width));
}

inline AbstractValue transfer(const SemExpr &e,
                              const std::map<std::string, AbstractValue> &env,
                              LatticeKind k) {
    std::map<std::string, detail::Dom> denv;
    for (const auto &kv : env) denv[kv.first] = detail::decode(kv.second, k);
#if defined(DYNAMO_HAS_WETSTONE_ANALYSIS)
    if(auto w=detail::wetstone_transfer(e,k,denv,Budget{}))return detail::encode(w->result);
#endif
    detail::Ctx ctx;
    ctx.kind = k;
    ctx.max_steps = std::numeric_limits<std::size_t>::max(); // single-pass, no budget
    detail::Dom r = detail::aeval(e, denv, ctx);
    return detail::encode(r);
}

inline AnalysisResult analyze(const SemanticModel &model, std::string_view op,
                              const std::map<std::string, Value> &inputs,
                              LatticeKind k, const Budget &b) {
    AnalysisResult res;
    res.status = AnalysisStatus::Unknown;
    res.iterations = 0;

    const OperationDecl *decl = model.find(op);
    if (!decl) return res; // missing operation -> Unknown, empty facts

    const SemExpr &root = decl->semantics;
    std::map<std::string, unsigned> vars, slots;
    detail::collect_names(root, vars, slots);

    std::map<std::string, detail::Dom> init;
    for (const auto &kv : vars) {
        const unsigned w = kv.second ? kv.second : 32;
        auto it = inputs.find(kv.first);
        init[kv.first] = (it == inputs.end())
            ? detail::make_top(k)                              // unknown input -> Top
            : detail::make_const(k, it->second.bits, w);       // concrete input -> abstract constant
    }

    detail::FixpointOutcome fp = detail::run_fixpoint(root, k, b, init);
    res.iterations = fp.iterations;

    const std::string result_name = decl->results.empty() ? "r" : decl->results.front().name;
    for (const auto &kv : fp.env)
        res.facts[kv.first] = detail::encode(kv.second).repr;
    res.facts[result_name] = detail::encode(fp.result).repr;

    if (fp.exhausted) {
        // Conservative: never a precise-but-unjustified constant on exhaustion.
        res.status = AnalysisStatus::Partial;
        res.facts[result_name] = detail::encode(detail::make_top(k)).repr;
    } else if (fp.converged) {
        res.status = AnalysisStatus::Complete;
    } else {
        res.status = AnalysisStatus::Unknown;
    }
    return res;
}

inline bool converges(const SemExpr &e, LatticeKind k, const Budget &b) {
    std::map<std::string, unsigned> vars, slots;
    detail::collect_names(e, vars, slots);
    std::map<std::string, detail::Dom> init;
    for (const auto &kv : vars) init[kv.first] = detail::make_top(k);
    for (const auto &kv : slots)
        init[kv.first] = detail::make_const(k, 0, kv.second ? kv.second : 32);
    detail::FixpointOutcome fp = detail::run_fixpoint(e, k, b, init);
    return fp.converged && !fp.exhausted;
}

} // namespace a04
} // namespace sem
} // namespace dynamo

#endif // DYNAMO_ABSTRACT_ANALYSIS_HPP
