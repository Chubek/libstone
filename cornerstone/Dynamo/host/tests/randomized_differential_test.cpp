// ===========================================================================
// randomized_differential_test.cpp — reproducible randomised differential
// testing of the bit-vector semantics across widths 9..63 and the 64-bit edge.
//
// What this is
// ------------
// Three INDEPENDENT implementations of `dynamo.semantic-model/v1` are evaluated
// on the SAME pseudo-randomly generated term:
//
//   A. `dynamo::sem::eval`        host/include/dynamo/semantic.hpp (canonical)
//   B. `dynamo::oracle::evaluate` host/include/dynamo/oracle.hpp   (oracle)
//   C. `dynamo::bitvec_ref`       host/include/dynamo/bitvec_ref.hpp (spec
//      transcription, driven here by a small recursive reference evaluator)
//
// A, B and C must agree on every generated term.  A disagreement is a
// FINDING, not a reason to tune an expectation: the run prints a SHRUNKEN
// reproducing term plus its case seed and exits non-zero.  Every known
// disagreement is recorded up front in `kExpectations` (checked BEFORE any
// random generation) with an explicit verdict:
//
//   expected-agree     both engines must produce the same observation;
//   known-divergence   the exact recorded divergence is reproduced (reason and
//                      docs/17 pointer in the table).  If the engines now
//                      agree the entry is reported as RESOLVED and still
//                      passes, so a fix on another branch cannot break this
//                      harness — but the table must then be updated;
//   undefined-input    the input is outside the defined domain and BOTH
//                      engines must refuse (no value may be invented).
//
// What this is NOT
// ----------------
// Passing this run is SAMPLED EVIDENCE, not a proof of equivalence.  Each
// width in 9..63 receives a handful of cases out of 2^w operand values.
// Widths 1..8 are covered EXHAUSTIVELY by host/tests/semantic_vectors_test.cpp
// (docs/17 §11 tables, every operand pair) and are deliberately NOT re-proven
// here; see the coverage epilogue.  Stateful operations (Store, Load,
// StateWrite, Seq, Call, Freeze) are outside the random grammar and appear only
// as explicit table probes.
//
// Reproduce
// ---------
//   c++ -std=c++20 -O2 -I host/include
//       host/tests/randomized_differential_test.cpp -o /tmp/rd && /tmp/rd
//   /tmp/rd --seed 0x1f2e3d4c5b6a7988 --cases 20000 --widths 9-63
//   /tmp/rd --seed 0x... --case-index 417        # one derived case only
// The master seed is printed at the start; it alone reproduces the run.
// ===========================================================================
#include <dynamo/bitvec_ref.hpp>
#include <dynamo/oracle.hpp>
#include <dynamo/semantic.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using dynamo::sem::Op;
using dynamo::sem::SemExpr;
using dynamo::sem::Value;
using Env = std::map<std::string, Value>;

namespace {

// Harness self-check: when set, the reference evaluator perturbs the result of
// this operator by one, so the failure + shrinking path can be exercised on
// demand (`--inject-divergence Add`). Never set during a normal run.
std::optional<Op> g_injected_op;

// ---------------------------------------------------------------------------
// Harness utilities
// ---------------------------------------------------------------------------
struct Obs {
    bool defined = false;
    std::uint64_t bits = 0;
    unsigned width = 0;
    bool trapped = false;
    std::string trap_reason;
    std::map<std::uint64_t, std::uint64_t> memory;
    std::map<std::string, std::uint64_t> slots;
};

std::string hex(std::uint64_t v) {
    char buf[24];
    std::snprintf(buf, sizeof(buf), "0x%llx", static_cast<unsigned long long>(v));
    return buf;
}

std::string hex_width(std::uint64_t v, unsigned w) {
    char buf[24];
    std::snprintf(buf, sizeof(buf), "0x%llx", static_cast<unsigned long long>(v));
    std::string s = buf;
    const std::size_t digits = (w + 3) / 4;
    std::string body = s.substr(2);
    while (body.size() < digits) body.insert(body.begin(), '0');
    return "0x" + body;
}

std::string one_line(const Obs &o) {
    std::string r = "defined=" + std::to_string(o.defined ? 1 : 0);
    if (o.defined) r += " bits=" + hex_width(o.bits, o.width) +
                        " width=" + std::to_string(o.width);
    r += " trapped=" + std::to_string(o.trapped ? 1 : 0);
    if (o.trapped && !o.trap_reason.empty()) r += " (" + o.trap_reason + ")";
    if (!o.memory.empty()) {
        r += " mem={";
        bool first = true;
        for (const auto &kv : o.memory) {
            if (!first) r += ",";
            first = false;
            r += hex(kv.first) + ":" + hex(kv.second);
        }
        r += "}";
    }
    if (!o.slots.empty()) {
        r += " slots={";
        bool first = true;
        for (const auto &kv : o.slots) {
            if (!first) r += ",";
            first = false;
            r += kv.first + "=" + hex(kv.second);
        }
        r += "}";
    }
    return r;
}

bool same_value(const Obs &a, const Obs &b) {
    if (a.defined != b.defined) return false;
    if (a.defined && (a.bits != b.bits || a.width != b.width)) return false;
    if (a.trapped != b.trapped) return false;
    return true;
}

Obs canonical_run(const SemExpr &e, const Env &env,
                  const dynamo::sem::SemanticModel *model = nullptr) {
    dynamo::sem::MachineState st;
    dynamo::sem::EvalResult r = dynamo::sem::eval(e, env, st, model);
    Obs o;
    o.defined = r.defined;
    o.bits = r.value.bits;
    o.width = r.value.width;
    o.trapped = st.trapped;
    o.trap_reason = st.trap_reason;
    o.memory = st.memory;
    o.slots = st.slots;
    return o;
}

Obs oracle_run(const SemExpr &e, const Env &env,
               const dynamo::sem::SemanticModel *model = nullptr) {
    dynamo::sem::MachineState st;
    dynamo::oracle::Outcome r = dynamo::oracle::evaluate(e, env, st, model);
    Obs o;
    o.defined = r.defined;
    o.bits = r.value.bits;
    o.width = r.value.width;
    o.trapped = st.trapped;
    o.trap_reason = st.trap_reason;
    o.memory = st.memory;
    o.slots = st.slots;
    return o;
}

// ---------------------------------------------------------------------------
// Reference evaluator over `bitvec_ref` (transcription of docs/17 §1-§6).
// Supports exactly the random grammar below; anything else is "unsupported"
// and never silently invented.
// ---------------------------------------------------------------------------
struct RefResult {
    bool supported = false;
    bool defined = false;
    std::uint64_t bits = 0;
    unsigned width = 0;
};

RefResult ref_eval(const SemExpr &e, const Env &env);

std::optional<std::uint64_t> ref_binary(Op op, std::uint64_t a, std::uint64_t b,
                                       unsigned w) {
    namespace r = dynamo::bitvec_ref;
    switch (op) {
    case Op::Add: return r::add(a, b, w);
    case Op::Sub: return r::sub(a, b, w);
    case Op::Mul: return r::mul(a, b, w);
    case Op::And: return r::bit_and(a, b, w);
    case Op::Or: return r::bit_or(a, b, w);
    case Op::Xor: return r::bit_xor(a, b, w);
    case Op::Shl: return r::shl(a, b, w);
    case Op::LShr: return r::lshr(a, b, w);
    case Op::AShr: return r::ashr(a, b, w);
    case Op::UDiv: return r::udiv(a, b, w);
    case Op::URem: return r::urem(a, b, w);
    case Op::SDiv: return r::sdiv(a, b, w);
    case Op::SRem: return r::srem(a, b, w);
    default: return std::nullopt; // not a bit-vector binary op
    }
}

RefResult ref_eval(const SemExpr &e, const Env &env) {
    namespace r = dynamo::bitvec_ref;
    RefResult out;
    out.supported = true;
    switch (e.op) {
    case Op::Const:
        out.defined = true;
        out.width = e.width;
        out.bits = r::mask_to(static_cast<std::uint64_t>(e.imm), e.width);
        return out;
    case Op::Var: {
        auto it = env.find(e.name);
        if (it == env.end()) return out;              // undefined (unbound)
        out.defined = true;
        out.width = e.width;
        out.bits = r::mask_to(it->second.bits, e.width);
        return out;
    }
    case Op::Undef:
    case Op::Poison:
        return out;                                    // undefined, supported
    case Op::Not:
    case Op::Neg: {
        RefResult a = ref_eval(e.args.at(0), env);
        if (!a.supported || !a.defined) return a;
        out.defined = true;
        out.width = e.width ? e.width : a.width;
        out.bits = (e.op == Op::Not) ? r::bit_not(a.bits, out.width)
                                     : r::neg(a.bits, out.width);
        return out;
    }
    case Op::Zext:
    case Op::Sext:
    case Op::Trunc:
    case Op::Bitcast: {
        RefResult a = ref_eval(e.args.at(0), env);
        if (!a.supported || !a.defined) return a;
        out.defined = true;
        out.width = e.width;
        switch (e.op) {
        case Op::Zext: out.bits = r::zext(a.bits, a.width, e.width); break;
        case Op::Sext: out.bits = r::sext(a.bits, a.width, e.width); break;
        case Op::Trunc: out.bits = r::trunc(a.bits, a.width, e.width); break;
        default: out.bits = r::bitcast(a.bits, a.width, e.width); break;
        }
        return out;
    }
    case Op::Select: {
        RefResult c = ref_eval(e.args.at(0), env);
        if (!c.supported || !c.defined) return c;
        RefResult chosen = ref_eval(e.args.at(c.bits != 0 ? 1 : 2), env);
        if (!chosen.supported) return chosen;
        return chosen;                                 // width unchanged
    }
    case Op::Eq: case Op::Ne: case Op::ULT: case Op::ULE: case Op::UGT:
    case Op::UGE: case Op::SLT: case Op::SLE: case Op::SGT: case Op::SGE: {
        RefResult a = ref_eval(e.args.at(0), env);
        if (!a.supported || !a.defined) return a;
        RefResult b = ref_eval(e.args.at(1), env);
        if (!b.supported || !b.defined) return b;
        const unsigned ow = std::max(e.args[0].width, e.args[1].width);
        std::uint64_t pred = 0;
        switch (e.op) {
        case Op::Eq: pred = r::eq(a.bits, b.bits, ow); break;
        case Op::Ne: pred = r::ne(a.bits, b.bits, ow); break;
        case Op::ULT: pred = r::ult(a.bits, b.bits, ow); break;
        case Op::ULE: pred = r::ule(a.bits, b.bits, ow); break;
        case Op::UGT: pred = r::ugt(a.bits, b.bits, ow); break;
        case Op::UGE: pred = r::uge(a.bits, b.bits, ow); break;
        case Op::SLT: pred = r::slt(a.bits, b.bits, ow); break;
        case Op::SLE: pred = r::sle(a.bits, b.bits, ow); break;
        case Op::SGT: pred = r::sgt(a.bits, b.bits, ow); break;
        default: pred = r::sge(a.bits, b.bits, ow); break;
        }
        out.defined = true;
        out.width = e.width == 0 ? 1 : e.width;
        out.bits = r::mask_to(pred, out.width);        // zero-extend predicate
        return out;
    }
    default: break;
    }
    // Binary arithmetic / bitwise / shift / division.
    if (e.args.size() == 2) {
        RefResult a = ref_eval(e.args.at(0), env);
        if (!a.supported || !a.defined) return a;
        RefResult b = ref_eval(e.args.at(1), env);
        if (!b.supported || !b.defined) return b;
        const unsigned w = e.width == 0 ? std::max(a.width, b.width) : e.width;
        auto v = ref_binary(e.op, a.bits, b.bits, w);
        if (!v.has_value()) {
            if (e.op == Op::UDiv || e.op == Op::URem || e.op == Op::SDiv ||
                e.op == Op::SRem) {
                out.defined = false;                   // normative trap
                out.width = w;
                return out;
            }
            out.supported = false;
            return out;
        }
        out.defined = true;
        out.width = w;
        out.bits = r::mask_to(*v, w);
        if (g_injected_op.has_value() && *g_injected_op == e.op)
            out.bits = r::mask_to(out.bits + 1, w);   // injected fault (self-check)
        return out;
    }
    out.supported = false;
    return out;
}

// ---------------------------------------------------------------------------
// Deterministic RNG (splitmix64) and term generation
// ---------------------------------------------------------------------------
struct Rng {
    std::uint64_t state = 0;
    std::uint64_t next() {
        state += 0x9E3779B97F4A7C15ULL;
        std::uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }
    std::uint64_t below(std::uint64_t n) { return n == 0 ? 0 : next() % n; }
    bool chance(unsigned pct) { return below(100) < pct; }
    template <class T, std::size_t N>
    const T &pick(const T (&a)[N]) {
        return a[below(N)];
    }
};

constexpr Op kArith[] = {Op::Add, Op::Sub, Op::Mul, Op::And, Op::Or, Op::Xor};
constexpr Op kShift[] = {Op::Shl, Op::LShr, Op::AShr};
constexpr Op kDiv[] = {Op::UDiv, Op::URem, Op::SDiv, Op::SRem};
constexpr Op kCmp[] = {Op::Eq, Op::Ne, Op::ULT, Op::ULE, Op::UGT,
                       Op::UGE, Op::SLT, Op::SLE, Op::SGT, Op::SGE};
constexpr Op kConv[] = {Op::Zext, Op::Sext, Op::Trunc, Op::Bitcast};

struct Widths {
    unsigned lo = 9, hi = 63;   // sampled range for random generation
    bool includes(unsigned w) const { return (w >= lo && w <= hi) || w == 64; }
    unsigned pick(Rng &r) const {
        // 1 in 6 random nodes uses the 64-bit edge width; otherwise uniform
        // over the configured range.
        if (r.chance(16)) return 64;
        if (hi < lo) return 64;
        return lo + static_cast<unsigned>(r.below(hi - lo + 1));
    }
};

// Boundary-biased operand bits for a given width: the 64-bit edges (0, 1,
// 2^63, 2^64-1, top bit set) plus random patterns.
std::uint64_t boundary_bits(Rng &r, unsigned w) {
    const std::uint64_t full = w >= 64 ? ~std::uint64_t{0} : ((std::uint64_t{1} << w) - 1);
    switch (r.below(10)) {
    case 0: return 0;
    case 1: return 1;
    case 2: return full;                                  // -1 / unsigned max
    case 3: return std::uint64_t{1} << (w - 1);           // signed min, top bit
    case 4: return (std::uint64_t{1} << (w - 1)) - 1;     // signed max
    case 5: return std::uint64_t{1} << (w - 1) | 1;       // top bit + 1
    case 6: return full - 1;
    default: return r.next() & full;                      // random pattern
    }
}

struct GenCtx {
    Rng rng;
    const Widths *widths = nullptr;
    std::map<std::string, unsigned> var_width;
    long node_budget = 0;
};

SemExpr gen_leaf(GenCtx &g, unsigned w) {
    g.node_budget++;
    if (!g.var_width.empty() && g.rng.chance(35)) {
        // Reuse an existing variable at ITS declared width; a Var node whose
        // declared width differs from the environment value would be an
        // ill-formed node and is not part of the random grammar.
        std::size_t k = static_cast<std::size_t>(g.rng.below(g.var_width.size()));
        auto it = g.var_width.begin();
        std::advance(it, static_cast<long>(k));
        return dynamo::sem::e_var(it->first, it->second);
    }
    const std::uint64_t bits = boundary_bits(g.rng, w);
    return dynamo::sem::e_const(std::bit_cast<long long>(bits), w);
}

SemExpr gen_term(GenCtx &g, int depth) {
    if (depth <= 0 || g.node_budget > 64) {
        return gen_leaf(g, g.widths->pick(g.rng));
    }
    g.node_budget++;
    const unsigned pick = static_cast<unsigned>(g.rng.below(100));
    if (pick < 42) {                                   // arithmetic / shift / div
        const unsigned w = g.widths->pick(g.rng);
        const bool mixed = g.rng.chance(25);
        const unsigned wa = mixed ? g.widths->pick(g.rng) : w;
        const unsigned wb = mixed ? g.widths->pick(g.rng) : w;
        SemExpr a = gen_term(g, depth - 1);
        SemExpr b = gen_term(g, depth - 1);
        a.width = wa;
        b.width = wb;
        Op op;
        const unsigned fam = static_cast<unsigned>(g.rng.below(100));
        if (fam < 55) op = kArith[g.rng.below(6)];
        else if (fam < 80) op = kShift[g.rng.below(3)];
        else op = kDiv[g.rng.below(4)];
        SemExpr e = dynamo::sem::e_bin(op, a, b);
        // 10% of the time declare a node width that is NOT max(wa, wb); §13
        // makes the node width authoritative for the operation.
        if (g.rng.chance(10)) e.width = g.widths->pick(g.rng);
        return e;
    }
    if (pick < 58) {                                   // comparison
        SemExpr a = gen_term(g, depth - 1);
        SemExpr b = gen_term(g, depth - 1);
        const bool mixed = g.rng.chance(25);
        if (!mixed) b.width = a.width;
        SemExpr e = dynamo::sem::e_cmp(kCmp[g.rng.below(10)], a, b);
        if (g.rng.chance(20)) e.width = g.widths->pick(g.rng); // zero-extended predicate
        return e;
    }
    if (pick < 74) {                                   // unary
        SemExpr a = gen_term(g, depth - 1);
        return dynamo::sem::e_unary(g.rng.chance(50) ? Op::Not : Op::Neg, a);
    }
    if (pick < 88) {                                   // conversion
        SemExpr a = gen_term(g, depth - 1);
        return dynamo::sem::e_conv(kConv[g.rng.below(4)], g.widths->pick(g.rng), a);
    }
    if (pick < 96) {                                   // select
        SemExpr c = gen_term(g, depth - 1);
        SemExpr t = gen_term(g, depth - 1);
        SemExpr f = gen_term(g, depth - 1);
        return dynamo::sem::e_select(c, t, f);
    }
    return gen_leaf(g, g.widths->pick(g.rng));
}

struct Case {
    std::uint64_t index = 0;
    std::uint64_t seed = 0;
    SemExpr expr;
    Env env;
};

Case make_case(std::uint64_t master, std::uint64_t index, const Widths &widths,
               int depth) {
    // Each case derives its own seed from the master seed and its index, so
    // `--seed N` alone reproduces the whole run.
    Rng mixer{master ^ (index * 0x9E3779B97F4A7C15ULL) ^ 0xD1B54A32D192ED03ULL};
    Case c;
    c.index = index;
    c.seed = mixer.next();
    GenCtx g;
    g.rng.state = c.seed;
    g.widths = &widths;
    // 0..3 free variables, each with a fixed declared width and a boundary-
    // biased value. A Var node always reuses its variable's declared width.
    const unsigned nvars = static_cast<unsigned>(g.rng.below(4));
    for (unsigned v = 0; v < nvars; ++v) {
        const unsigned w = widths.pick(g.rng);
        const std::string name = "v" + std::to_string(v);
        g.var_width[name] = w;
        c.env[name] = Value{boundary_bits(g.rng, w), w};
    }
    c.expr = gen_term(g, depth);
    return c;
}

// ---------------------------------------------------------------------------
// Shrinking: drop subterms while the failure persists
// ---------------------------------------------------------------------------
using Predicate = std::function<bool(const SemExpr &, const Env &)>;

long node_count(const SemExpr &e) {
    long n = 1;
    for (const auto &a : e.args) n += node_count(a);
    return n;
}

void collect_var_names(const SemExpr &e, std::set<std::string> &names) {
    if (e.op == Op::Var) names.insert(e.name);
    for (const auto &a : e.args) collect_var_names(a, names);
}

SemExpr shrink(const SemExpr &root, const Env &env, const Predicate &fails,
               bool &shrank) {
    SemExpr best = root;
    bool changed = true;
    while (changed) {
        changed = false;
        // Depth-first: try to replace each non-root subterm with a minimal
        // leaf of the same width, keeping the first replacement that still
        // fails. Deterministic order; bounded by the node count.
        std::function<bool(SemExpr &)> walk = [&](SemExpr &node) -> bool {
            for (auto &child : node.args) {
                const unsigned w = child.width;
                const std::array<std::uint64_t, 4> candidates{
                    0, 1, w >= 64 ? ~std::uint64_t{0} : ((std::uint64_t{1} << w) - 1),
                    std::uint64_t{1} << (w ? w - 1 : 0)};
                // Simplicity rank: 0 < 1 < all-ones < sign bit < anything else;
                // a variable leaf ranks worst. A replacement is only attempted
                // when it is strictly simpler, so the loop terminates.
                auto rank = [&](const SemExpr &n, std::uint64_t v) -> unsigned {
                    if (v == 0) return 0;
                    if (v == 1) return 1;
                    if (v == candidates[2]) return 2;
                    if (n.width && v == candidates[3]) return 3;
                    return 4;
                };
                if (!child.args.empty()) {
                    // Non-leaf: replacement strictly reduces the node count.
                    const SemExpr original = child;
                    for (std::uint64_t v : candidates) {
                        child = dynamo::sem::e_const(std::bit_cast<long long>(v), w);
                        if (fails(best, env)) {
                            shrank = true;
                            return true;
                        }
                    }
                    child = original;
                    if (walk(child)) return true;
                    continue;
                }
                // Leaf: only move to a simpler constant (or replace a variable).
                const unsigned cur = child.op == Op::Const && w > 0
                                         ? rank(child,
                                                dynamo::bitvec_ref::mask_to(
                                                    static_cast<std::uint64_t>(child.imm), w))
                                         : 4;
                const SemExpr original = child;
                for (std::uint64_t v : candidates) {
                    if (rank(child, v) >= cur) continue;
                    child = dynamo::sem::e_const(std::bit_cast<long long>(v), w);
                    if (fails(best, env)) {
                        shrank = true;
                        return true;
                    }
                }
                child = original;
            }
            return false;
        };
        if (walk(best)) changed = true;
    }
    return best;
}

// ---------------------------------------------------------------------------
// Expectation table (checked before random generation)
// ---------------------------------------------------------------------------
enum class Verdict { ExpectedAgree, KnownDivergence, UndefinedInput };
const char *verdict_name(Verdict v) {
    switch (v) {
    case Verdict::ExpectedAgree: return "expected-agree";
    case Verdict::KnownDivergence: return "known-divergence";
    case Verdict::UndefinedInput: return "undefined-input";
    }
    return "?";
}

struct Expectation {
    const char *id;
    Verdict verdict;
    const char *reason;          // why, and the docs/17 / O-9 pointer
    std::function<SemExpr()> build;
    Env env;
    bool preseed = false;        // seed slots["s"]=5 and memory[3]=9 first
    // Recorded observation for KnownDivergence (both engines).
    bool record_canonical = false;
    Obs canonical;
    bool record_oracle = false;
    Obs oracle;
    // optional hard pin for expected-agree entries
    bool has_expected = false;
    std::uint64_t expected_bits = 0;
    unsigned expected_width = 0;
};

constexpr std::uint64_t kSlotSeed = 5;
constexpr std::uint64_t kMemSeed = 9;

Obs canonical_run_seeded(const SemExpr &e, const Env &env, bool preseed) {
    dynamo::sem::MachineState st;
    if (preseed) { st.slots["s"] = kSlotSeed; st.memory[3] = kMemSeed; }
    dynamo::sem::EvalResult r = dynamo::sem::eval(e, env, st, nullptr);
    Obs o;
    o.defined = r.defined;
    o.bits = r.value.bits;
    o.width = r.value.width;
    o.trapped = st.trapped;
    o.trap_reason = st.trap_reason;
    o.memory = st.memory;
    o.slots = st.slots;
    return o;
}

Obs oracle_run_seeded(const SemExpr &e, const Env &env, bool preseed) {
    dynamo::sem::MachineState st;
    if (preseed) { st.slots["s"] = kSlotSeed; st.memory[3] = kMemSeed; }
    dynamo::oracle::Outcome r = dynamo::oracle::evaluate(e, env, st, nullptr);
    Obs o;
    o.defined = r.defined;
    o.bits = r.value.bits;
    o.width = r.value.width;
    o.trapped = st.trapped;
    o.trap_reason = st.trap_reason;
    o.memory = st.memory;
    o.slots = st.slots;
    return o;
}

} // namespace

int main(int argc, char **argv) {
    std::uint64_t master = 0x5EEDD1A4C0FFEE11ULL;
    long cases = 100000;
    Widths widths;
    int depth = 3;
    long only_index = -1;
    for (int i = 1; i < argc; ++i) {
        std::string_view a = argv[i];
        auto need = [&](const char *flag) -> const char * {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "%s requires a value\n", flag);
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--seed") {
            master = std::strtoull(need("--seed"), nullptr, 0);
        } else if (a == "--cases") {
            cases = std::strtol(need("--cases"), nullptr, 0);
            if (cases < 1) { std::fprintf(stderr, "--cases must be >= 1\n"); return 2; }
        } else if (a == "--widths") {
            const char *v = need("--widths");
            unsigned lo = 0, hi = 0;
            if (std::sscanf(v, "%u-%u", &lo, &hi) != 2 || lo < 1 || hi > 63 || lo > hi) {
                std::fprintf(stderr, "--widths expects a-b with 1 <= a <= b <= 63 (64 is always sampled)\n");
                return 2;
            }
            widths.lo = lo;
            widths.hi = hi;
        } else if (a == "--depth") {
            depth = static_cast<int>(std::strtol(need("--depth"), nullptr, 0));
            if (depth < 1 || depth > 6) { std::fprintf(stderr, "--depth must be 1..6\n"); return 2; }
        } else if (a == "--case-index") {
            only_index = std::strtol(need("--case-index"), nullptr, 0);
            if (only_index < 0) { std::fprintf(stderr, "--case-index must be >= 0\n"); return 2; }
        } else if (a == "--inject-divergence") {
            const std::string_view name = need("--inject-divergence");
            auto parsed = dynamo::sem::op_from_name(name);
            if (!parsed.has_value()) {
                std::fprintf(stderr, "--inject-divergence: unknown operation %.*s\n",
                             static_cast<int>(name.size()), name.data());
                return 2;
            }
            g_injected_op = *parsed;
        } else if (a == "--help" || a == "-h") {
            std::printf("usage: %s [--seed N] [--cases N] [--widths a-b] [--depth D] "
                        "[--case-index K]\n", argv[0]);
            return 0;
        } else {
            std::fprintf(stderr, "unknown argument: %.*s\n", static_cast<int>(a.size()), a.data());
            return 2;
        }
    }

    std::printf("=== randomised differential test: sem::eval vs oracle vs bitvec_ref ===\n");
    std::printf("master seed : %s  (%llu)\n", hex(master).c_str(),
                static_cast<unsigned long long>(master));
    std::printf("cases       : %ld%s\n", cases,
                only_index >= 0 ? (std::string(" (single case index ") +
                                   std::to_string(only_index) + ")").c_str() : "");
    std::printf("widths      : %u-%u sampled, 64 always sampled (--widths to change)\n",
                widths.lo, widths.hi);
    std::printf("reproduce   : %s --seed %s --cases %ld\n", argv[0], hex(master).c_str(), cases);
    if (g_injected_op.has_value())
        std::printf("SELF-CHECK  : INJECTED DIVERGENCE in the reference evaluator for op "
                    "'%s' — this run MUST fail and must print a minimised reproducer.\n",
                    std::string(dynamo::sem::op_name(*g_injected_op)).c_str());
    std::printf("\n");

    int failures = 0;
    int resolved = 0;
    int diverged_entries = 0;

    // -- 1. expectation table (before any random generation) ----------------
    std::printf("--- expectation table (checked before random generation) ---\n");
    std::vector<Expectation> table;

    table.clear();
    using dynamo::sem::e_bin;
    using dynamo::sem::e_cmp;
    using dynamo::sem::e_const;
    using dynamo::sem::e_conv;
    using dynamo::sem::e_freeze;
    using dynamo::sem::e_parallel;
    using dynamo::sem::e_select;
    using dynamo::sem::e_state_write;
    using dynamo::sem::e_store;
    using dynamo::sem::e_unary;
    using dynamo::sem::e_var;

    // O-9 historical reproducers: 8-bit left shift with a 16-bit count, and a
    // 16-bit arithmetic shift of an 8-bit 0x80.  The COMPLETION.md record is
    // "(1 vs 0)" and "(0x40 vs 0xc0)"; both came from mixing the shifted
    // operand's width with the node width.  docs/17 §1/§5/§13 now make the
    // node width authoritative and the two engines agree at this revision, so
    // the entries are expected-agree.  A recurrence is an O-9 regression.
    table.push_back({"o9-shl8-by-16count", Verdict::ExpectedAgree,
                     "O-9: 8-bit value 1 shl 16-bit count 8; node width 16 (docs/17 "
                     "§1/§5/§13) => 0x100 in both engines. Historical O-9 pair was (1 vs 0).",
                     [] { return e_bin(Op::Shl, e_const(1, 8), e_const(8, 16)); },
                     {}, false, false, {}, false, {}, true, 0x100, 16});
    table.push_back({"o9-shl8-node-width-8", Verdict::ExpectedAgree,
                     "O-9: hand-built shl node width 8 over a 16-bit amount 0x100; the "
                     "amount reduces to 0 at width 8, so s=0 and the result is 0x1.",
                     [] {
                         SemExpr e;
                         e.op = Op::Shl;
                         e.width = 8;
                         e.args = {e_const(1, 8), e_const(0x100, 16)};
                         return e;
                     }, {}, false, false, {}, false, {}, true, 0x1, 8});
    table.push_back({"o9-ashr-8bit-80-by-1", Verdict::ExpectedAgree,
                     "O-9: arithmetic shift right by 1 of an 8-bit 0x80 at width 8 => "
                     "0xc0 (sign fill). Historical pair was (0x40 vs 0xc0).",
                     [] { return e_bin(Op::AShr, e_const(0x80, 8), e_const(1, 8)); },
                     {}, false, false, {}, false, {}, true, 0xc0, 8});
    table.push_back({"o9-ashr16-of-i8-80", Verdict::ExpectedAgree,
                     "O-9: node width 16 over an 8-bit 0x80 is +128 at width 16, so "
                     "ashr by 1 is 0x40 (not 0xc0). docs/17 §13 mixed-width tie-break.",
                     [] { return e_bin(Op::AShr, e_const(0x80, 8), e_const(1, 16)); },
                     {}, false, false, {}, false, {}, true, 0x40, 16});

    // Divergences found on this revision and since FIXED (W02 §15 and the
    // oracle follow-up). They are kept as `expected-agree` regression guards:
    // if the two engines drift apart again, these entries FAIL instead of
    // silently reporting a reproduced divergence.
    {
        Obs canon, orac;
        SemExpr e = e_parallel({e_state_write("s", e_const(5, 8)),
                                e_state_write("s", e_const(7, 8))});
        canon = canonical_run_seeded(e, {}, true);
        orac = oracle_run_seeded(e, {}, true);
        table.push_back({"divergence-parallel-same-value-write", Verdict::ExpectedAgree,
                         "docs/17 §9.2 requires the append-only write log precisely because a "
                         "state diff cannot see a write whose value equals the snapshot value. "
                         "The evaluator logs the same-value write and traps on the conflict; the "
                         "oracle diffs state, misses it and commits. Finding: oracle.hpp.",
                         [e] { return e; }, {}, true, true, canon, true, orac});
    }
    {
        Obs canon, orac;
        SemExpr e = e_freeze(e_store(e_const(3, 8), e_const(9, 8)));
        canon = canonical_run_seeded(e, {}, false);
        orac = oracle_run_seeded(e, {}, false);
        table.push_back({"divergence-freeze-void-statement", Verdict::ExpectedAgree,
                         "docs/17 §7: a statement (Store/StateWrite, width 0) has no value to "
                         "define; freeze of a void node is undefined. The evaluator returns "
                         "undefined; the oracle invents a defined width-0 value. Finding: "
                         "oracle.hpp eval_unary(Freeze).",
                         [e] { return e; }, {}, false, true, canon, true, orac});
    }
    {
        Obs canon, orac;
        SemExpr e;
        e.op = Op::UDiv;
        e.width = 0;
        e.args = {e_const(6, 8), e_const(2, 8)};
        canon = canonical_run_seeded(e, {}, false);
        orac = oracle_run_seeded(e, {}, false);
        table.push_back({"divergence-width0-division", Verdict::ExpectedAgree,
                         "Width 0 is outside the value domain (docs/17 §1: 1 <= width <= 64). "
                         "The evaluator falls back to max(operand widths) and yields 0x3; the "
                         "oracle reduces to width 0, sees a zero divisor and traps. Ill-formed "
                         "node: neither answer is normative, but they differ.",
                         [e] { return e; }, {}, false, true, canon, true, orac});
    }

    // Refusal entries: both engines must refuse and neither may invent a value.
    table.push_back({"undefined-udiv-by-zero", Verdict::UndefinedInput,
                     "docs/17 §6: unsigned division by zero traps; no value is produced.",
                     [] { return e_bin(Op::UDiv, e_const(7, 16), e_const(0, 16)); }, {}, false, false, {}, false, {}});
    table.push_back({"undefined-srem-by-zero", Verdict::UndefinedInput,
                     "docs/17 §6: signed remainder by zero traps; no value is produced.",
                     [] { return e_bin(Op::SRem, e_const(0x8000, 16), e_const(0, 16)); }, {}, false, false, {}, false, {}});
    table.push_back({"undefined-undef-operand", Verdict::UndefinedInput,
                     "docs/17 §7: any operation consuming an undefined operand is undefined.",
                     [] { return e_bin(Op::Add, dynamo::sem::e_undef(16), e_const(1, 16)); }, {}, false, false, {}, false, {}});
    table.push_back({"undefined-poison-operand", Verdict::UndefinedInput,
                     "docs/17 §7: Poison evaluates to undefined and propagates.",
                     [] { return e_unary(Op::Not, dynamo::sem::e_poison(12)); }, {}, false, false, {}, false, {}});

    for (auto &t : table) {
        const SemExpr e = t.build();
        const Obs canon = canonical_run_seeded(e, t.env, t.preseed);
        const Obs orac = oracle_run_seeded(e, t.env, t.preseed);
        const bool agree = same_value(canon, orac);
        std::string verdict_line;
        bool ok = true;
        switch (t.verdict) {
        case Verdict::ExpectedAgree:
            if (!agree) {
                ok = false;
                verdict_line = "MISMATCH (expected agreement)";
            } else {
                verdict_line = "agree";
            }
            if (t.has_expected) {
                const bool pinned = canon.defined && canon.bits == t.expected_bits &&
                                    canon.width == t.expected_width;
                verdict_line += " (pinned " + hex_width(t.expected_bits, t.expected_width) +
                                "/w" + std::to_string(t.expected_width) + ")";
                if (!pinned) {
                    ok = false;
                    verdict_line += " RECORDED VALUE CHANGED";
                }
            }
            break;
        case Verdict::UndefinedInput:
            if (canon.defined || orac.defined) {
                ok = false;
                verdict_line = std::string("REFUSAL MISSING (") +
                               (canon.defined ? "eval accepted" : "") +
                               (canon.defined && orac.defined ? ", " : "") +
                               (orac.defined ? "oracle accepted" : "") + ")";
            } else {
                verdict_line = "both refuse";
            }
            break;
        case Verdict::KnownDivergence:
            if (agree) {
                verdict_line = "RESOLVED (engines now agree; update this entry "
                               "to expected-agree)";
                ++resolved;
            } else if (t.record_canonical && t.record_oracle &&
                       same_value(canon, t.canonical) && same_value(orac, t.oracle)) {
                verdict_line = "known-divergence reproduced";
                ++diverged_entries;
            } else {
                ok = false;
                verdict_line = "DIVERGENCE CHANGED (third shape; table must be updated)";
            }
            break;
        }
        std::printf("%-4s %-34s %-16s %s\n", ok ? "ok" : "FAIL", t.id,
                    verdict_name(t.verdict), verdict_line.c_str());
        if (!ok || t.verdict == Verdict::KnownDivergence) {
            std::printf("       term : %s\n", dynamo::sem::expr_to_sexp(e).c_str());
            std::printf("       eval : %s\n", one_line(canon).c_str());
            std::printf("       oracle: %s\n", one_line(orac).c_str());
            std::printf("       why  : %s\n", t.reason);
        }
        if (!ok) ++failures;
    }

    if (resolved > 0)
        std::printf("\nnote: %d known-divergence entr%s now agree (a fix landed); "
                    "update the table to expected-agree.\n",
                    resolved, resolved == 1 ? "y" : "ies");

    // -- 2. random differential run ----------------------------------------
    std::printf("\n--- random differential run ---\n");
    std::set<std::pair<std::string, unsigned>> op_width_pairs;
    std::map<unsigned, long> cases_per_root_width;
    std::set<unsigned> widths_sampled;
    long evaluated = 0;
    long undefined_cases = 0;

    std::function<void(const SemExpr &)> record_nodes = [&](const SemExpr &e) {
        const unsigned w = e.op == Op::Eq || e.op == Op::Ne || e.op == Op::ULT ||
                                   e.op == Op::ULE || e.op == Op::UGT || e.op == Op::UGE ||
                                   e.op == Op::SLT || e.op == Op::SLE || e.op == Op::SGT ||
                                   e.op == Op::SGE
                               ? std::max(e.args.empty() ? 0u : e.args[0].width,
                                          e.args.size() < 2 ? 0u : e.args[1].width)
                               : e.width;
        op_width_pairs.emplace(std::string(dynamo::sem::op_name(e.op)), w);
        if (widths.includes(w)) widths_sampled.insert(w);
        for (const auto &a : e.args) record_nodes(a);
    };

    const long first = only_index >= 0 ? only_index : 0;
    const long last = only_index >= 0 ? only_index : cases - 1;
    for (long i = first; i <= last && failures < 5; ++i) {
        const Case k = make_case(master, static_cast<std::uint64_t>(i), widths, depth);
        const Obs canon = canonical_run(k.expr, k.env);
        const Obs orac = oracle_run(k.expr, k.env);
        const RefResult ref = ref_eval(k.expr, k.env);
        if (!ref.supported) {
            std::printf("FAIL (internal): reference evaluator does not support the "
                        "generated term: %s\n", dynamo::sem::expr_to_sexp(k.expr).c_str());
            ++failures;
            break;
        }
        ++evaluated;
        cases_per_root_width[k.expr.width]++;
        record_nodes(k.expr);
        if (!canon.defined) ++undefined_cases;

        const bool engines_agree = same_value(canon, orac);
        const bool ref_agrees = ref.defined == canon.defined &&
                                (!ref.defined || (ref.bits == canon.bits &&
                                                  ref.width == canon.width));
        if (engines_agree && ref_agrees) continue;

        ++failures;
        std::printf("\nFAILURE at case index %ld\n", i);
        std::printf("  case seed : %s\n", hex(k.seed).c_str());
        std::printf("  master seed: %s  reproduce with: %s --seed %s --case-index %ld\n",
                    hex(master).c_str(), argv[0], hex(master).c_str(), i);
        std::printf("  term      : %s\n", dynamo::sem::expr_to_sexp(k.expr).c_str());
        std::printf("  width     : %u\n", k.expr.width);
        std::printf("  eval      : %s\n", one_line(canon).c_str());
        std::printf("  oracle    : %s\n", one_line(orac).c_str());
        std::printf("  bitvec_ref: %s\n",
                    ref.defined ? ("defined bits=" + hex_width(ref.bits, ref.width) +
                                   " width=" + std::to_string(ref.width)).c_str()
                                : "undefined (trap)");
        std::printf("  free vars : ");
        std::set<std::string> names;
        collect_var_names(k.expr, names);
        if (names.empty()) std::printf("(none)");
        for (const auto &n : names) {
            auto it = k.env.find(n);
            if (it == k.env.end()) std::printf("%s=?", n.c_str());
            else std::printf("%s=%s(w%u) ", n.c_str(),
                             hex_width(it->second.bits, it->second.width).c_str(),
                             it->second.width);
        }
        std::printf("\n");

        // Shrink while the SAME kind of failure persists.
        Predicate fails = [&](const SemExpr &cand, const Env &env) {
            const Obs cc = canonical_run(cand, env);
            const Obs oc = oracle_run(cand, env);
            const RefResult rr = ref_eval(cand, env);
            if (!rr.supported) return false;
            const bool ea = same_value(cc, oc);
            const bool ra = rr.defined == cc.defined &&
                            (!rr.defined || (rr.bits == cc.bits && rr.width == cc.width));
            return !(ea && ra);
        };
        bool shrank = false;
        const SemExpr minimal = shrink(k.expr, k.env, fails, shrank);
        if (shrank) {
            const Obs mc = canonical_run(minimal, k.env);
            const Obs mo = oracle_run(minimal, k.env);
            const RefResult mr = ref_eval(minimal, k.env);
            std::printf("  minimal   : %s   (%ld -> %ld nodes)\n",
                        dynamo::sem::expr_to_sexp(minimal).c_str(),
                        node_count(k.expr), node_count(minimal));
            std::printf("    eval      : %s\n", one_line(mc).c_str());
            std::printf("    oracle    : %s\n", one_line(mo).c_str());
            std::printf("    bitvec_ref: %s\n",
                        mr.defined ? ("defined bits=" + hex_width(mr.bits, mr.width) +
                                      " width=" + std::to_string(mr.width)).c_str()
                                   : "undefined (trap)");
            std::string sexp = dynamo::sem::expr_to_sexp(minimal);
            std::string escaped;
            for (char ch : sexp) {
                if (ch == '"' || ch == '\\') escaped += '\\';
                escaped += ch;
            }
            std::printf("    add this line to kExpectations once triaged:\n");
            std::printf("      {\"<new-id>\", Verdict::..., \"...\", []{ return "
                        "dynamo::sem::sexp_to_expr(\"%s\"); }, {}, false, ...}\n",
                        escaped.c_str());
        }
    }

    // -- 3. coverage epilogue ----------------------------------------------
    const std::size_t widths_in_range =
        widths.hi >= widths.lo ? (widths.hi - widths.lo + 1) : 0;
    std::size_t sampled_in_range = 0;
    for (unsigned w = widths.lo; w <= widths.hi && widths.hi >= widths.lo; ++w)
        if (widths_sampled.count(w)) ++sampled_in_range;

    std::printf("\n--- coverage (SAMPLED, NOT EXHAUSTIVE) ---\n");
    std::printf("random cases evaluated : %ld (undefined results: %ld)\n", evaluated,
                undefined_cases);
    std::set<std::string> ops_seen;
    for (const auto &p : op_width_pairs) ops_seen.insert(p.first);
    std::printf("distinct (op,width)    : %zu pairs over %zu distinct grammar ops\n",
                op_width_pairs.size(), ops_seen.size());
    std::printf("                         (a few nodes legally carry width 1: comparison "
                "predicates and selects of them)\n");
    std::printf("widths %u..%u sampled   : %zu of %zu", widths.lo, widths.hi,
                sampled_in_range, widths_in_range);
    if (!cases_per_root_width.empty()) {
        unsigned minw = 0, maxw = 0;
        long minc = -1, maxc = -1;
        for (const auto &kv : cases_per_root_width) {
            if (minc < 0 || kv.second < minc) { minc = kv.second; minw = kv.first; }
            if (kv.second > maxc) { maxc = kv.second; maxw = kv.first; }
        }
        std::printf("; root-width cases min=%ld(w%u) max=%ld(w%u)", minc, minw, maxc, maxw);
    }
    std::printf("\n");
    std::printf("widths NOT sampled here: ");
    bool any_missing = false;
    for (unsigned w = widths.lo; w <= widths.hi && widths.hi >= widths.lo; ++w) {
        if (!widths_sampled.count(w)) { std::printf("%u ", w); any_missing = true; }
    }
    if (!any_missing) std::printf("(none in %u..%u)", widths.lo, widths.hi);
    std::printf("\nwidth 64 edge cases    : always sampled (0, 1, 2^63, 2^64-1, top-bit "
                "patterns, random)\n");
    std::printf("NOT re-proven here     : widths 1..8. Their EXHAUSTIVE tables live in "
                "docs/17 §11 and are checked pair-by-pair by host/tests/"
                "semantic_vectors_test.cpp.\n");
    std::printf("stateful semantics     : outside the random grammar; only the table probes "
                "above (Parallel, Store, Freeze, traps) touch them.\n");
    std::printf("verdict                : sampled evidence for %ld terms, NOT a proof of "
                "equivalence for any width.\n\n", evaluated);

    if (failures > 0) {
        std::printf("RESULT: FAIL (%d unexpected disagreement%s; %d known divergence%s "
                    "still recorded)\n", failures, failures == 1 ? "" : "s",
                    diverged_entries, diverged_entries == 1 ? "" : "s");
        return 1;
    }
    std::printf("RESULT: PASS (no unexpected disagreement; %d known divergence%s recorded "
                "and reproduced; %d resolved)\n", diverged_entries,
                diverged_entries == 1 ? "" : "s", resolved);
    std::printf("scope : sampled differential evidence, not a proof.\n");
    return 0;
}
