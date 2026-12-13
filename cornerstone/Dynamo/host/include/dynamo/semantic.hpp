#ifndef DYNAMO_SEMANTIC_HPP
#define DYNAMO_SEMANTIC_HPP

// ===========================================================================
// Dynamo canonical, typed, representation-independent semantic model.
// Protocol: dynamo.semantic-model/v1   (see docs/DECISION_LOG.md ADR-001)
//
// This is the FROZEN, PUBLISHED interface contract (A00). It is the single
// authoritative source consumed by every downstream engine (analysis, rewrite,
// proof, synthesis, interpretation, lowering, pipelines). It is intentionally
// header-only and self-contained (standard library only), so every facet can be
// compiled and tested in isolation. No JSONCPP / Lua / SMTLIB2 linkage is needed
// to build against this header.
//
// Design rules honored here:
//   * representation independence: an OperationDecl has a `representation` tag,
//     not a fixed opcode; semantics is an expression tree, not an enum switch.
//   * explicit, versioned semantics: every model and operation carries a Version.
//   * stable deterministic ids: stable_id() is a content hash, never an index.
//   * deterministic serialization: to_json()/from_json() and canonical_form().
//   * modular arithmetic with NO undefined behaviour (instruction 75): all
//     arithmetic is unsigned wrap then mask; shifts are width-masked; division
//     by zero traps instead of invoking UB.
//   * strongly typed verdicts/statuses (instruction 72): enums, not strings.
// ===========================================================================

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dynamo {
namespace sem {

// --------------------------------------------------------------------------
// 1. Versioning
// --------------------------------------------------------------------------
struct Version {
    unsigned major = 1, minor = 0, patch = 0;
    constexpr Version() = default;
    constexpr Version(unsigned ma, unsigned mi, unsigned pa)
        : major(ma), minor(mi), patch(pa) {}
    std::string to_string() const {
        return std::to_string(major) + "." + std::to_string(minor) + "." +
               std::to_string(patch);
    }
    // Strict, lossless parse of `MAJOR.MINOR.PATCH` (W05 finding 2).
    //
    // Historical defect: `sscanf("%u.%u.%u")` wrapped a 40-digit component to
    // 4294967295 and silently accepted trailing garbage ("1.0.0junk"), leading
    // zeros ("01.0.0"), a sign ("-1.0.0") and a fourth component ("1.0.0.0").
    // A version that does not round-trip through to_string() is REFUSED, never
    // truncated: the field is `unsigned`, so each component must be a plain
    // decimal in 0..2^32-1 with no leading zeros and no trailing input.
    static Version parse(std::string_view s) {
        auto bad = [&](const char *why) {
            return std::runtime_error("invalid semantic version: " + std::string(s) +
                                      " (" + why + ")");
        };
        unsigned parts[3] = {0, 0, 0};
        std::size_t i = 0;
        for (unsigned k = 0; k < 3; ++k) {
            if (k > 0) {
                if (i >= s.size() || s[i] != '.') throw bad("expected '.'");
                ++i;
            }
            const std::size_t start = i;
            std::uint64_t v = 0;
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
                if (i - start >= 10) throw bad("component does not fit in 32 bits");
                v = v * 10 + static_cast<std::uint64_t>(s[i] - '0');
                if (v > 0xFFFFFFFFull) throw bad("component does not fit in 32 bits");
                ++i;
            }
            if (i == start) throw bad("component is empty");
            if (i - start > 1 && s[start] == '0') throw bad("component has a leading zero");
            parts[k] = static_cast<unsigned>(v);
        }
        if (i != s.size()) throw bad("trailing characters");
        return Version(parts[0], parts[1], parts[2]);
    }
    constexpr bool compatible_with(const Version &o) const {
        return major == o.major && minor == o.minor; // same major.minor line
    }
    constexpr bool operator==(const Version &o) const {
        return major == o.major && minor == o.minor && patch == o.patch;
    }
};
inline constexpr Version kModelVersion{1, 0, 0};
inline constexpr const char *kProtocol = "dynamo.semantic-model/v1";

// --------------------------------------------------------------------------
// 2. Strongly typed verdicts / statuses (instruction 72)
// --------------------------------------------------------------------------
enum class Verdict {
    Proved,           // obligation discharged by a solver or a sound fast path
    Disproved,        // a concrete counterexample / refutation exists
    Unknown,          // timeout, budget exhaustion, unsupported, solver unknown
    Certified,        // accompanied by an independently checkable certificate
    Conditional,      // holds only under declared assumptions/preconditions
    TrustedAssumption,// discharged relative to unproven declared assumptions
    Error             // malformed obligation / certificate
};
inline std::string_view to_string(Verdict v) {
    switch (v) {
    case Verdict::Proved: return "proved";
    case Verdict::Disproved: return "disproved";
    case Verdict::Unknown: return "unknown";
    case Verdict::Certified: return "certified";
    case Verdict::Conditional: return "conditional";
    case Verdict::TrustedAssumption: return "trusted assumption";
    case Verdict::Error: return "error";
    }
    return "unknown";
}
inline std::optional<Verdict> verdict_from_string(std::string_view s) {
    if (s == "proved") return Verdict::Proved;
    if (s == "disproved") return Verdict::Disproved;
    if (s == "unknown") return Verdict::Unknown;
    if (s == "certified") return Verdict::Certified;
    if (s == "conditional") return Verdict::Conditional;
    if (s == "trusted assumption") return Verdict::TrustedAssumption;
    if (s == "error") return Verdict::Error;
    return std::nullopt;
}
// A verdict that may be relied upon as a proof gate.
inline bool is_proof_grade(Verdict v) {
    return v == Verdict::Proved || v == Verdict::Certified;
}
enum class AnalysisStatus { Complete, Partial, Unknown, Error };
enum class RewriteStatus { Applied, Rejected, Error };
enum class Truth { Satisfied, Violated, Unknown };
enum class SynthesisStatus { Found, Exhausted, Unknown, Error };

// --------------------------------------------------------------------------
// 3. Effect bitmask
// --------------------------------------------------------------------------
enum class Effect : std::uint32_t {
    None = 0,
    Pure = 1u << 0,
    ReadsMemory = 1u << 1,
    WritesMemory = 1u << 2,
    MayTrap = 1u << 3,
    MayDiverge = 1u << 4,
    Observable = 1u << 5,
    External = 1u << 6,
    Control = 1u << 7,
    StateRead = 1u << 8,
    StateWrite = 1u << 9,
};
struct EffectSet {
    std::uint32_t bits = 0;
    constexpr EffectSet() = default;
    constexpr explicit EffectSet(std::uint32_t b) : bits(b) {}
    constexpr EffectSet(Effect e) : bits(static_cast<std::uint32_t>(e)) {}
    constexpr EffectSet &add(Effect e) { bits |= static_cast<std::uint32_t>(e); return *this; }
    constexpr bool has(Effect e) const { return (bits & static_cast<std::uint32_t>(e)) != 0; }
    constexpr bool pure() const {
        return !has(Effect::ReadsMemory) && !has(Effect::WritesMemory) &&
               !has(Effect::MayTrap) && !has(Effect::MayDiverge) &&
               !has(Effect::Observable) && !has(Effect::External) &&
               !has(Effect::StateRead) && !has(Effect::StateWrite) &&
               !has(Effect::Control);
    }
    std::string to_string() const; // defined after helpers
};
// Free-function tables are defined in section 12; forward-declare for the
// serialization helpers that live inside SemanticModel (section 10).
inline std::string_view effect_name(Effect e);
inline std::optional<Effect> effect_from_name(std::string_view s);

// --------------------------------------------------------------------------
// 4. Stable deterministic identifiers (FNV-1a 64-bit content hash)
// --------------------------------------------------------------------------
using EntityId = std::uint64_t;
inline EntityId stable_id(std::string_view s) {
    std::uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : s) {
        h ^= static_cast<std::uint64_t>(c);
        h *= 1099511628211ULL;
    }
    return h;
}

// --------------------------------------------------------------------------
// 5. Types and type constraints
// --------------------------------------------------------------------------
enum class TypeKind { Int, Bool, Float, Bits, Vector, Pointer, Token, Custom };
struct Type {
    TypeKind kind = TypeKind::Int;
    unsigned width = 32;      // bits (or lane count for Vector)
    std::string name;         // Custom tag / vector element type / address space
    bool operator==(const Type &o) const {
        return kind == o.kind && width == o.width && name == o.name;
    }
    bool operator!=(const Type &o) const { return !(*this == o); }
    std::string to_string() const; // defined below
};
inline Type t_int(unsigned w) { return Type{TypeKind::Int, w, {}}; }
inline Type t_bool() { return Type{TypeKind::Bool, 1, {}}; }
inline Type t_bits(unsigned w) { return Type{TypeKind::Bits, w, {}}; }
inline Type t_float(unsigned w) { return Type{TypeKind::Float, w, {}}; }
inline Type t_vector(unsigned n, std::string elem) {
    return Type{TypeKind::Vector, n, std::move(elem)};
}
inline Type t_pointer(std::string space) {
    return Type{TypeKind::Pointer, 64, std::move(space)};
}
inline Type t_token(std::string effect) {
    return Type{TypeKind::Token, 0, std::move(effect)};
}
inline Type t_custom(std::string name) {
    return Type{TypeKind::Custom, 0, std::move(name)};
}
inline std::string Type::to_string() const {
    switch (kind) {
    case TypeKind::Int: return "int:" + std::to_string(width);
    case TypeKind::Bool: return "bool";
    case TypeKind::Float: return "float:" + std::to_string(width);
    case TypeKind::Bits: return "bits:" + std::to_string(width);
    case TypeKind::Vector: return "vec:" + std::to_string(width) + ":" + name;
    case TypeKind::Pointer: return "ptr:" + name;
    case TypeKind::Token: return "token:" + name;
    case TypeKind::Custom: return "custom:" + name;
    }
    return "custom:?";
}
inline Type type_from_string(std::string_view s) {
    auto colon = s.find(':');
    std::string head = std::string(s.substr(0, colon));
    std::string rest = colon == std::string_view::npos
                           ? std::string{}
                           : std::string(s.substr(colon + 1));
    auto num = [&](std::string_view v) -> unsigned {
        unsigned x = 0;
        const auto [end, error] = std::from_chars(v.data(), v.data() + v.size(), x);
        if (v.empty() || error != std::errc{} || end != v.data() + v.size())
            throw std::runtime_error("invalid numeric type parameter: " + std::string(s));
        return x;
    };
    if (head == "int") return t_int(num(rest));
    if (head == "bool" && colon == std::string_view::npos) return t_bool();
    if (head == "float") return t_float(num(rest));
    if (head == "bits") return t_bits(num(rest));
    if (head == "ptr") return t_pointer(rest);
    if (head == "token") return t_token(rest);
    if (head == "custom") return t_custom(rest);
    if (head == "vec") {
        auto c = rest.find(':');
        unsigned n = num(rest.substr(0, c));
        std::string elem = c == std::string::npos ? "int" : rest.substr(c + 1);
        return t_vector(n, elem);
    }
    throw std::runtime_error("unknown type: " + std::string(s));
}

struct TypeConstraint {
    enum class Kind { Equal, SameWidth, Integer, WidthIn, Distinct } kind = Kind::Equal;
    std::vector<unsigned> indices;   // operand indices the constraint ranges over
    std::vector<unsigned> widths;    // for WidthIn
    std::string to_string() const {
        std::string k;
        switch (kind) {
        case Kind::Equal: k = "Equal"; break;
        case Kind::SameWidth: k = "SameWidth"; break;
        case Kind::Integer: k = "Integer"; break;
        case Kind::WidthIn: k = "WidthIn"; break;
        case Kind::Distinct: k = "Distinct"; break;
        }
        std::string r = k + "(";
        for (std::size_t i = 0; i < indices.size(); ++i)
            r += (i ? "," : "") + std::to_string(indices[i]);
        r += ")";
        return r;
    }
};
inline TypeConstraint c_equal(std::vector<unsigned> ix) {
    return TypeConstraint{TypeConstraint::Kind::Equal, std::move(ix), {}};
}
inline TypeConstraint c_same_width(std::vector<unsigned> ix) {
    return TypeConstraint{TypeConstraint::Kind::SameWidth, std::move(ix), {}};
}
inline TypeConstraint c_integer(std::vector<unsigned> ix) {
    return TypeConstraint{TypeConstraint::Kind::Integer, std::move(ix), {}};
}
inline TypeConstraint c_width_in(std::vector<unsigned> ix, std::vector<unsigned> w) {
    return TypeConstraint{TypeConstraint::Kind::WidthIn, std::move(ix), std::move(w)};
}

// --------------------------------------------------------------------------
// 6. Semantic expression tree (ArchSem-like, representation independent)
// --------------------------------------------------------------------------
enum class Op {
    Const, Var,
    Add, Sub, Mul, And, Or, Xor, Shl, LShr, AShr,
    UDiv, URem, SDiv, SRem,
    Not, Neg,
    Eq, Ne, ULT, ULE, UGT, UGE, SLT, SLE, SGT, SGE,
    Select, Zext, Sext, Trunc, Bitcast,
    Load, Store, StateRead, StateWrite,
    Seq, Parallel, Trap, Undef, Poison, Freeze, Call,
};
inline std::string_view op_name(Op o);
inline std::optional<Op> op_from_name(std::string_view s);

struct SemExpr {
    Op op = Op::Const;
    unsigned width = 0;            // result width in bits (0 == void/statement)
    long long imm = 0;             // Const literal
    std::string name;              // Var name / State slot / Call target
    std::vector<SemExpr> args;
};

inline unsigned mask_width(unsigned a, unsigned b) { return std::max(a, b); }
inline SemExpr e_const(long long v, unsigned w) {
    SemExpr e; e.op = Op::Const; e.width = w; e.imm = v; return e;
}
inline SemExpr e_var(std::string n, unsigned w) {
    SemExpr e; e.op = Op::Var; e.width = w; e.name = std::move(n); return e;
}
inline SemExpr e_bin(Op o, SemExpr a, SemExpr b) {
    SemExpr e; e.op = o; e.width = mask_width(a.width, b.width);
    e.args = {std::move(a), std::move(b)}; return e;
}
inline SemExpr e_cmp(Op o, SemExpr a, SemExpr b) {
    SemExpr e; e.op = o; e.width = 1;
    e.args = {std::move(a), std::move(b)}; return e;
}
inline SemExpr e_unary(Op o, SemExpr a) {
    SemExpr e; e.op = o; e.width = a.width; e.args = {std::move(a)}; return e;
}
inline SemExpr e_select(SemExpr c, SemExpr t, SemExpr f) {
    SemExpr e; e.op = Op::Select; e.width = mask_width(t.width, f.width);
    e.args = {std::move(c), std::move(t), std::move(f)}; return e;
}
inline SemExpr e_conv(Op o, unsigned w, SemExpr a) {
    SemExpr e; e.op = o; e.width = w; e.args = {std::move(a)}; return e;
}
inline SemExpr e_load(unsigned w, SemExpr addr) {
    SemExpr e; e.op = Op::Load; e.width = w; e.args = {std::move(addr)}; return e;
}
inline SemExpr e_store(SemExpr addr, SemExpr val) {
    SemExpr e; e.op = Op::Store; e.width = 0;
    e.args = {std::move(addr), std::move(val)}; return e;
}
inline SemExpr e_state_read(std::string slot, unsigned w) {
    SemExpr e; e.op = Op::StateRead; e.width = w; e.name = std::move(slot); return e;
}
inline SemExpr e_state_write(std::string slot, SemExpr val) {
    SemExpr e; e.op = Op::StateWrite; e.width = 0;
    e.name = std::move(slot); e.args = {std::move(val)}; return e;
}
inline SemExpr e_seq(std::vector<SemExpr> xs) {
    SemExpr e; e.op = Op::Seq; e.width = xs.empty() ? 0 : xs.back().width;
    e.args = std::move(xs); return e;
}
inline SemExpr e_parallel(std::vector<SemExpr> xs) {
    SemExpr e; e.op = Op::Parallel; e.width = xs.empty() ? 0 : xs.back().width;
    e.args = std::move(xs); return e;
}
inline SemExpr e_trap() { SemExpr e; e.op = Op::Trap; e.width = 0; return e; }
inline SemExpr e_undef(unsigned w) { SemExpr e; e.op = Op::Undef; e.width = w; return e; }
inline SemExpr e_poison(unsigned w) { SemExpr e; e.op = Op::Poison; e.width = w; return e; }
inline SemExpr e_freeze(SemExpr a) { return e_unary(Op::Freeze, std::move(a)); }
inline SemExpr e_call(std::string target, std::vector<SemExpr> args) {
    SemExpr e; e.op = Op::Call; e.width = args.empty() ? 0 : args.back().width;
    e.name = std::move(target); e.args = std::move(args); return e;
}

// Canonical S-expression structural form (deterministic; used for hashing/certs).
inline std::string quote(std::string_view s) {
    std::string r = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') r += '\\';
        r += c;
    }
    return r + "\"";
}
// Uniform canonical form: (Op <width> <op-specific-fields> <args...>).
// Emitting the result width for EVERY node makes the width part of the
// structural identity and lets the parser reconstruct conversions, selects,
// phis and comparisons exactly (no implicit "width = first arg" guess).
inline std::string expr_to_sexp(const SemExpr &e) {
    std::string r = "(" + std::string(op_name(e.op)) + " " +
                    std::to_string(e.width);
    switch (e.op) {
    case Op::Const:
        r += " " + std::to_string(e.imm);
        break;
    case Op::Var:
    case Op::StateRead:
        r += " " + quote(e.name);
        break;
    case Op::StateWrite:
    case Op::Call:
        r += " " + quote(e.name);
        for (const auto &a : e.args) r += " " + expr_to_sexp(a);
        break;
    case Op::Trap:
    case Op::Undef:
    case Op::Poison:
        break;
    default:
        for (const auto &a : e.args) r += " " + expr_to_sexp(a);
        break;
    }
    return r + ")";
}

// --------------------------------------------------------------------------
// 6b. Width discipline (NORMATIVE — docs/17-bitvector-semantics.md §15)
//
// O-9's residue was not "the evaluator and the oracle disagree about shifts"
// (they agree); it was that the *width rule* was re-derived independently in
// every backend, so an ill-formed node (one whose declared width is outside the
// value domain) produced a defined answer in one engine and no answer in
// another. This section is the SINGLE SOURCE for the three width decisions:
//
//   1. `operation_width(e)`        — §1/§5: a value node's declared width.
//   2. `compare_operand_width(e)`  — §3: comparisons use max(operand widths).
//   3. `shift_amount(raw, w)`      — §5/§15: the shift/rotate amount is the
//      operand converted to the operation width, i.e. `raw mod 2^w`.
//
// `convert_to_width` is the one conversion rule behind (1) and (3): reduce a
// bit pattern modulo 2^w (zero-extension when narrower, low bits when wider).
// EVERY backend (sem::eval, the independent oracle, the normalizer, the SMT
// encoder) calls these helpers instead of re-deriving the rule, so the four
// cannot drift apart again.
//
// A value node must declare `1 <= width <= 64` (§1). Outside that domain there
// is no value: `check_value_widths` reports it, `sexp_to_expr` refuses it at
// ingestion, and every backend fails closed (§15.3).
// --------------------------------------------------------------------------

inline constexpr unsigned kValueWidthMax = 64;

// mask(w) = 2^w - 1 for 1 <= w <= 64. mask(0) == 0 and mask(w > 64) == 2^64-1
// are defensive extensions for malformed nodes, outside the value domain.
inline std::uint64_t mask_of(unsigned w) {
    if (w >= kValueWidthMax) return ~std::uint64_t{0};
    if (w == 0) return 0;
    return (std::uint64_t{1} << w) - 1;
}

// §1: the value domain is 1 <= width <= 64.
inline bool is_value_width(unsigned w) { return w >= 1 && w <= kValueWidthMax; }

// §1/§13/§15: the one operand conversion. Zero-extends a narrower operand and
// keeps the low bits of a wider one — both are `x mod 2^w`.
inline std::uint64_t convert_to_width(std::uint64_t bits, unsigned w) {
    return bits & mask_of(w);
}

// §5/§15: the shift/rotate amount at operation width w. The amount is an
// unsigned number `raw mod 2^w`; it is NOT taken modulo w, and it is not read at
// the amount operand's own width. Callers then test `shift_saturates`.
inline std::uint64_t shift_amount(std::uint64_t raw, unsigned w) {
    return convert_to_width(raw, w);
}
inline bool shift_saturates(std::uint64_t s, unsigned w) { return s >= w; }

// §6b.1: does this op produce a value of its own declared `width`? False for
// statements (no value), aggregates (the value is the last child), calls (the
// value is the callee's), and the undefinedness markers / freeze (their value
// width comes from the operand). Everything else must declare 1..64.
inline bool produces_declared_value(Op o) {
    switch (o) {
    case Op::Undef: case Op::Poison: case Op::Freeze:
    case Op::Store: case Op::StateWrite: case Op::Trap:
    case Op::Seq: case Op::Parallel: case Op::Call:
        return false;
    default:
        return true;
    }
}

// §5: the width-dependent shift/rotate family. `Rotl`/`Rotr` do not exist in
// `dynamo.semantic-model/v1`; when added they MUST use shift_amount() too.
inline bool is_shift_op(Op o) {
    return o == Op::Shl || o == Op::LShr || o == Op::AShr;
}

// §1/§5: the operation width of a value node — the node's declared width.
inline unsigned operation_width(const SemExpr &e) { return e.width; }

// §3: comparisons compare at the wider operand's width, never at the result
// (predicate) width.
inline unsigned compare_operand_width(const SemExpr &e) {
    unsigned ow = 0;
    for (const auto &a : e.args) ow = std::max(ow, a.width);
    return ow;
}

// §1/§15.3: a first-failure width-domain check over a whole tree.
struct WidthIssue {
    std::string where;
    std::string message;
};
inline std::optional<WidthIssue> check_value_widths(const SemExpr &e,
                                                    const std::string &where = "$") {
    if (produces_declared_value(e.op) && !is_value_width(e.width))
        return WidthIssue{where,
                          std::string("node '") + std::string(op_name(e.op)) +
                              "' declares width " + std::to_string(e.width) +
                              "; the value domain is 1.." +
                              std::to_string(kValueWidthMax) +
                              " (docs/17-bitvector-semantics.md §1, §15)"};
    for (std::size_t i = 0; i < e.args.size(); ++i) {
        const std::string sub = where + "/" + std::string(op_name(e.op)) + "[" +
                                std::to_string(i) + "]";
        if (auto issue = check_value_widths(e.args[i], sub)) return issue;
    }
    return std::nullopt;
}

// Throws `std::runtime_error` naming the offending node. This is the ingestion
// gate (see SexpParser::parse below): a node outside the value domain is not a
// program, so it is REFUSED rather than silently reinterpreted.
inline void require_value_widths(const SemExpr &e) {
    if (auto issue = check_value_widths(e))
        throw std::runtime_error("width discipline: " + issue->where + ": " +
                                 issue->message);
}

// --------------------------------------------------------------------------
// 7. Traits
// --------------------------------------------------------------------------
enum class Trait { Commutative, Associative, Idempotent, Pure, Terminating, Vectorizable };
inline std::string_view trait_name(Trait t) {
    switch (t) {
    case Trait::Commutative: return "Commutative";
    case Trait::Associative: return "Associative";
    case Trait::Idempotent: return "Idempotent";
    case Trait::Pure: return "Pure";
    case Trait::Terminating: return "Terminating";
    case Trait::Vectorizable: return "Vectorizable";
    }
    return "?";
}
inline std::optional<Trait> trait_from_name(std::string_view s) {
    if (s == "Commutative") return Trait::Commutative;
    if (s == "Associative") return Trait::Associative;
    if (s == "Idempotent") return Trait::Idempotent;
    if (s == "Pure") return Trait::Pure;
    if (s == "Terminating") return Trait::Terminating;
    if (s == "Vectorizable") return Trait::Vectorizable;
    return std::nullopt;
}

// --------------------------------------------------------------------------
// 8. Operation declaration (canonical signature, authoritative semantics)
// --------------------------------------------------------------------------
struct Operand {
    std::string name;
    Type type;
};
struct OperationDecl {
    std::string name;                 // stable identifier
    Version introduced = kModelVersion;
    std::string representation = "custom"; // linear|tree|graph|stack|register|custom
    std::vector<Operand> operands;
    std::vector<Operand> results;
    std::vector<Trait> traits;
    EffectSet effects;
    std::vector<TypeConstraint> constraints;
    SemExpr semantics;                // authoritative state transformation
    EntityId id() const {
        return stable_id(expr_to_sexp(semantics) + "|" + name + "|" +
                         introduced.to_string());
    }
};

struct ValidationIssue {
    std::string where;
    std::string message;
    bool fatal = true;
};
struct ValidationReport {
    std::vector<ValidationIssue> issues;
    bool ok() const {
        for (const auto &i : issues) if (i.fatal) return false;
        return true;
    }
    std::string to_string() const {
        if (issues.empty()) return "valid";
        std::string r;
        for (const auto &i : issues)
            r += (i.fatal ? "[error] " : "[warn] ") + i.where + ": " + i.message + "\n";
        return r;
    }
};

// --------------------------------------------------------------------------
// 9. Minimal deterministic JSON (self-contained, dependency-free)
// --------------------------------------------------------------------------
namespace json {
inline constexpr std::size_t kMaxDocumentBytes = 16u << 20;
inline constexpr std::size_t kMaxDocumentDepth = 64;
inline constexpr std::size_t kMaxDocumentValues = 1u << 20;

struct NestingLimit : std::runtime_error {
    NestingLimit() : std::runtime_error("JSON nesting exceeds " +
                                        std::to_string(kMaxDocumentDepth) + " containers") {}
};

struct J {
    J() noexcept;
    J(const J &);
    J(J &&) noexcept;
    J &operator=(const J &);
    J &operator=(J &&) noexcept;
    ~J() noexcept;
    enum class K { Null, Bool, Int, Str, Arr, Obj } k = K::Null;
    bool b = false;
    long long i = 0;
    std::string s;
    std::vector<J> arr;
    std::vector<std::pair<std::string, J>> obj;
    const J *get(const std::string &key) const {
        for (const auto &p : obj) if (p.first == key) return &p.second;
        return nullptr;
    }
    std::string str(const std::string &key, const std::string &d = "") const {
        const J *v = get(key);
        return (v && v->k == K::Str) ? v->s : d;
    }
    long long num(const std::string &key, long long d = 0) const {
        const J *v = get(key);
        return (v && v->k == K::Int) ? v->i : d;
    }
    bool boolean(const std::string &key, bool d = false) const {
        const J *v = get(key);
        return (v && v->k == K::Bool) ? v->b : d;
    }
    const std::vector<J> *array(const std::string &key) const {
        const J *v = get(key);
        return (v && v->k == K::Arr) ? &v->arr : nullptr;
    }
    static J S(std::string v) { J j; j.k = K::Str; j.s = std::move(v); return j; }
    static J I(long long v) { J j; j.k = K::Int; j.i = v; return j; }
    static J B(bool v) { J j; j.k = K::Bool; j.b = v; return j; }
    static J A() { J j; j.k = K::Arr; return j; }
    static J O() { J j; j.k = K::Obj; return j; }
};

// Instantiate the recursive object member only after J is complete.
inline J::J() noexcept = default;
inline J::J(const J &) = default;
inline J::J(J &&) noexcept = default;
inline J &J::operator=(const J &) = default;
inline J &J::operator=(J &&) noexcept = default;
inline J::~J() noexcept = default;

inline std::string escape(std::string_view s) {
    std::string r;
    for (unsigned char c : s) {
        switch (c) {
        case '"': r += "\\\""; break;
        case '\\': r += "\\\\"; break;
        case '\n': r += "\\n"; break;
        case '\r': r += "\\r"; break;
        case '\t': r += "\\t"; break;
        default:
            if (c < 0x20) { char buf[8]; std::snprintf(buf, sizeof(buf), "\\u%04x", c); r += buf; }
            else r += static_cast<char>(c);
        }
    }
    return r;
}

inline std::string write(const J &j) {
    switch (j.k) {
    case J::K::Null: return "null";
    case J::K::Bool: return j.b ? "true" : "false";
    case J::K::Int: return std::to_string(j.i);
    case J::K::Str: return "\"" + escape(j.s) + "\"";
    case J::K::Arr: {
        std::string r = "[";
        for (std::size_t i = 0; i < j.arr.size(); ++i)
            r += (i ? "," : "") + write(j.arr[i]);
        return r + "]";
    }
    case J::K::Obj: {
        std::string r = "{";
        for (std::size_t i = 0; i < j.obj.size(); ++i) {
            if (i) r += ",";
            r += "\"";
            r += escape(j.obj[i].first);
            r += "\":";
            r += write(j.obj[i].second);
        }
        return r + "}";
    }
    }
    return "null";
}

class Parser {
public:
    explicit Parser(std::string_view text) : s_(text) {}
    J parse() {
        if (s_.size() > kMaxDocumentBytes)
            throw std::runtime_error("JSON byte budget exhausted");
        J v = value(0);
        ws();
        if (pos_ != s_.size())
            throw std::runtime_error("trailing JSON content at offset " +
                                     std::to_string(pos_));
        return v;
    }
private:
    std::string_view s_;
    std::size_t pos_ = 0;
    std::size_t remaining_ = kMaxDocumentValues;
    void ws() {
        while (pos_ < s_.size() && std::string_view(" \t\r\n").find(s_[pos_]) !=
                                      std::string_view::npos) ++pos_;
    }
    char peek() { ws(); return pos_ < s_.size() ? s_[pos_] : '\0'; }
    char take() { ws(); return pos_ < s_.size() ? s_[pos_++] : '\0'; }
    void expect(char c) {
        char g = take();
        if (g != c)
            throw std::runtime_error(std::string("expected '") + c + "' got '" + g + "'");
    }
    J value(std::size_t depth) {
        if (remaining_ == 0)
            throw std::runtime_error("JSON value budget exhausted");
        --remaining_;
        char c = peek();
        if (c == '{' || c == '[') {
            if (depth == kMaxDocumentDepth)
                throw NestingLimit();
            return c == '{' ? object(depth) : array(depth);
        }
        if (c == '"') { J j; j.k = J::K::Str; j.s = string(); return j; }
        if (c == 't' || c == 'f') return literal_bool();
        if (c == 'n') return literal_null();
        if (c == '-' || (c >= '0' && c <= '9')) return number();
        throw std::runtime_error(std::string("unexpected JSON char '") + c + "'");
    }
    J object(std::size_t depth) {
        J j = J::O(); expect('{');
        if (peek() == '}') { expect('}'); return j; }
        // W05 finding 1: duplicate keys are REFUSED at any depth. The parser
        // used to be last-wins while J::get() is first-wins, so
        // {"protocol":"garbage","protocol":"dynamo.semantic-model/v1"} parsed
        // "successfully" and was then read two different ways by two readers.
        std::set<std::string> seen;
        for (;;) {
            (void)peek();                 // skip whitespace so the offset is exact
            const std::size_t key_offset = pos_;
            std::string key = string();
            if (!seen.insert(key).second)
                throw std::runtime_error("duplicate JSON key \"" + key +
                                         "\" at offset " +
                                         std::to_string(key_offset));
            expect(':');
            j.obj.emplace_back(std::move(key), value(depth + 1));
            char c = take();
            if (c == '}') break;
            if (c != ',') throw std::runtime_error("expected ',' or '}' in object");
        }
        return j;
    }
    J array(std::size_t depth) {
        J j = J::A(); expect('[');
        if (peek() == ']') { expect(']'); return j; }
        for (;;) {
            j.arr.push_back(value(depth + 1));
            char c = take();
            if (c == ']') break;
            if (c != ',') throw std::runtime_error("expected ',' or ']' in array");
        }
        return j;
    }
    // ------------------------------------------------------------------
    // String decoding (W05 findings 1/3): strict UTF-8, no raw control bytes,
    // no NUL, no lone surrogates, `\uXXXX` escapes decoded to real UTF-8
    // (surrogate pairs included) so a string can never be silently reduced to
    // '?' or truncated at an embedded NUL.
    // ------------------------------------------------------------------
    static std::string hex_byte(unsigned char c) {
        char buf[8];
        std::snprintf(buf, sizeof(buf), "0x%02X", static_cast<unsigned>(c));
        return buf;
    }
    // Append one Unicode scalar value as canonical UTF-8.
    static void append_codepoint(std::string &r, std::uint32_t cp) {
        if (cp == 0)
            throw std::runtime_error("NUL is not allowed in a JSON string");
        if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            throw std::runtime_error("invalid Unicode code point in JSON string");
        if (cp < 0x80) {
            r += static_cast<char>(cp);
        } else if (cp < 0x800) {
            r += static_cast<char>(0xC0 | (cp >> 6));
            r += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            r += static_cast<char>(0xE0 | (cp >> 12));
            r += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            r += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            r += static_cast<char>(0xF0 | (cp >> 18));
            r += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            r += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            r += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }
    // Validate and copy one multi-byte UTF-8 sequence starting at `pos_`
    // (RFC 3629: no overlongs, no surrogates, nothing above U+10FFFF).
    void append_raw_utf8(std::string &r) {
        const auto at = [&](std::size_t i) {
            return static_cast<unsigned char>(s_[i]);
        };
        const unsigned char b0 = at(pos_);
        unsigned extra = 0;
        std::uint32_t cp = 0;
        std::uint32_t lowest = 0;
        if ((b0 & 0xE0) == 0xC0) { extra = 1; cp = b0 & 0x1Fu; lowest = 0x80; }
        else if ((b0 & 0xF0) == 0xE0) { extra = 2; cp = b0 & 0x0Fu; lowest = 0x800; }
        else if ((b0 & 0xF8) == 0xF0) { extra = 3; cp = b0 & 0x07u; lowest = 0x10000; }
        else throw std::runtime_error("invalid UTF-8 leading byte " + hex_byte(b0) +
                                      " at offset " + std::to_string(pos_));
        if (pos_ + extra >= s_.size())
            throw std::runtime_error("truncated UTF-8 sequence at offset " +
                                     std::to_string(pos_));
        for (unsigned i = 1; i <= extra; ++i) {
            const unsigned char b = at(pos_ + i);
            if ((b & 0xC0) != 0x80)
                throw std::runtime_error("invalid UTF-8 continuation byte " +
                                         hex_byte(b) + " at offset " +
                                         std::to_string(pos_ + i));
            cp = (cp << 6) | (b & 0x3Fu);
        }
        if (cp < lowest)
            throw std::runtime_error("overlong UTF-8 sequence at offset " +
                                     std::to_string(pos_));
        if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            throw std::runtime_error("invalid UTF-8 code point at offset " +
                                     std::to_string(pos_));
        if (cp == 0)
            throw std::runtime_error("NUL is not allowed in a JSON string");
        r.append(s_.substr(pos_, extra + 1));   // already canonical
        pos_ += extra + 1;
    }
    std::uint32_t hex4() {
        if (pos_ + 4 > s_.size())
            throw std::runtime_error("truncated \\u escape in JSON string");
        std::uint32_t v = 0;
        for (unsigned i = 0; i < 4; ++i) {
            const char c = s_[pos_ + i];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<std::uint32_t>(c - 'A' + 10);
            else throw std::runtime_error("invalid \\u escape digit in JSON string");
        }
        pos_ += 4;
        return v;
    }
    std::string string() {
        const std::size_t start_offset = pos_;
        expect('"');
        std::string r;
        while (pos_ < s_.size()) {
            const unsigned char c = static_cast<unsigned char>(s_[pos_]);
            if (c == '"') { ++pos_; return r; }
            if (c == '\\') {
                ++pos_;
                if (pos_ >= s_.size()) break;
                const char e = s_[pos_++];
                switch (e) {
                case 'n': r += '\n'; break;
                case 'r': r += '\r'; break;
                case 't': r += '\t'; break;
                case 'b': r += '\b'; break;
                case 'f': r += '\f'; break;
                case '"': r += '"'; break;
                case '\\': r += '\\'; break;
                case '/': r += '/'; break;
                case 'u': {
                    std::uint32_t cp = hex4();
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        // High surrogate: must be followed by a low surrogate.
                        if (pos_ + 1 < s_.size() && s_[pos_] == '\\' && s_[pos_ + 1] == 'u') {
                            pos_ += 2;
                            const std::uint32_t lo = hex4();
                            if (lo < 0xDC00 || lo > 0xDFFF)
                                throw std::runtime_error(
                                    "invalid low surrogate in JSON \\u escape");
                            cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                        } else {
                            throw std::runtime_error(
                                "lone high surrogate in JSON \\u escape");
                        }
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        throw std::runtime_error("lone low surrogate in JSON \\u escape");
                    }
                    append_codepoint(r, cp);
                    break;
                }
                default:
                    throw std::runtime_error(std::string("invalid JSON escape \\") + e);
                }
                continue;
            }
            // A raw control byte is invalid JSON *and* the exact shape of the
            // NUL injection finding: refuse rather than pass it through.
            if (c < 0x20)
                throw std::runtime_error("raw control character " + hex_byte(c) +
                                         " in JSON string at offset " +
                                         std::to_string(pos_));
            if (c < 0x80) { r += static_cast<char>(c); ++pos_; continue; }
            append_raw_utf8(r);
        }
        throw std::runtime_error("unterminated JSON string starting at offset " +
                                 std::to_string(start_offset));
    }
    J literal_bool() {
        if (s_.compare(pos_, 4, "true") == 0) { pos_ += 4; return J::B(true); }
        if (s_.compare(pos_, 5, "false") == 0) { pos_ += 5; return J::B(false); }
        throw std::runtime_error("bad boolean literal");
    }
    J literal_null() {
        if (s_.compare(pos_, 4, "null") == 0) { pos_ += 4; return J(); }
        throw std::runtime_error("bad null literal");
    }
    J number() {
        std::size_t start = pos_;
        if (peek() == '-') ++pos_;
        const std::size_t digits = pos_;
        while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_])))
            ++pos_;
        if (pos_ == digits)
            throw std::runtime_error("bad JSON number at offset " + std::to_string(start));
        // W05 finding 2 class (lossy numeric parse): the value must fit in the
        // model's `long long` exactly. `sscanf("%lld")` saturated silently, so a
        // 40-digit literal round-tripped to 9223372036854775807.
        const bool negative = s_[start] == '-';
        std::uint64_t magnitude = 0;
        for (std::size_t i = digits; i < pos_; ++i) {
            const unsigned d = static_cast<unsigned>(s_[i] - '0');
            // Accumulate up to 2^63 (the magnitude of INT64_MIN); a positive
            // value above 2^63-1 is rejected after the loop.
            if (magnitude > (0x8000000000000000ull - d) / 10)
                throw std::runtime_error("JSON integer out of range at offset " +
                                         std::to_string(start));
            magnitude = magnitude * 10 + d;
        }
        if (!negative && magnitude > 0x7FFFFFFFFFFFFFFFull)
            throw std::runtime_error("JSON integer out of range at offset " +
                                     std::to_string(start));
        long long v = 0;
        if (negative)
            v = (magnitude == 0x8000000000000000ull)
                    ? std::numeric_limits<long long>::min()
                    : -static_cast<long long>(magnitude);
        else
            v = static_cast<long long>(magnitude);
        return J::I(v);
    }
};
inline J parse(std::string_view text) { return Parser(text).parse(); }
} // namespace json

// S-expression parser for SemExpr (canonical serialized semantics).
class SexpParser {
public:
    explicit SexpParser(std::string_view t) : s_(t) {}
    SemExpr parse() {
        if (s_.size() > (1u << 20))
            throw std::runtime_error("semantic expression byte budget exhausted");
        SemExpr e = expr(0);
        ws();
        if (pos_ != s_.size())
            throw std::runtime_error("trailing sexp content");
        // INGESTION GATE (docs/17 §15.2): every text path into SemExpr —
        // `sexp_to_expr`, `SemanticModel::from_json`, certificates, pipelines —
        // passes through here. A value node outside the 1..64 value domain is
        // refused with a diagnostic; it is never silently reinterpreted at a
        // width some later backend happens to invent.
        require_value_widths(e);
        return e;
    }
private:
    std::string_view s_;
    std::size_t pos_ = 0;
    std::size_t remaining_ = 100000;
    void ws() {
        while (pos_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[pos_]))) ++pos_;
    }
    char peek() { ws(); return pos_ < s_.size() ? s_[pos_] : '\0'; }
    std::string atom() {
        ws();
        if (pos_ < s_.size() && s_[pos_] == '"') {
            ++pos_;
            std::string r;
            while (pos_ < s_.size() && s_[pos_] != '"') {
                char c = s_[pos_++];
                if (c == '\\' && pos_ < s_.size()) c = s_[pos_++];
                r += c;
            }
            if (pos_ < s_.size()) ++pos_;
            return r;
        }
        std::size_t st = pos_;
        while (pos_ < s_.size() &&
               !std::isspace(static_cast<unsigned char>(s_[pos_])) &&
               s_[pos_] != '(' && s_[pos_] != ')') ++pos_;
        return std::string(s_.substr(st, pos_ - st));
    }
    SemExpr expr(std::size_t depth) {
        if (depth > 256)
            throw std::runtime_error("semantic expression nesting budget exhausted");
        if (remaining_ == 0)
            throw std::runtime_error("semantic expression node budget exhausted");
        --remaining_;
        ws();
        if (pos_ >= s_.size() || s_[pos_] != '(')
            throw std::runtime_error("expected '(' in semantic expression");
        ++pos_;
        std::string tag = atom();
        const auto parsed_op = op_from_name(tag);
        if (!parsed_op)
            throw std::runtime_error("unknown semantic operation: " + tag);
        Op op = *parsed_op;
        SemExpr e; e.op = op;
        auto num = [&]() -> long long {
            const std::string a = atom();
            long long value = 0;
            const auto [end, error] = std::from_chars(a.data(), a.data() + a.size(), value);
            if (error != std::errc{} || end != a.data() + a.size())
                throw std::runtime_error("invalid integer in semantic expression");
            return value;
        };
        const auto width = num();
        if (width < 0 || !std::in_range<unsigned>(width))
            throw std::runtime_error("invalid width in semantic expression");
        e.width = static_cast<unsigned>(width);
        switch (op) {
        case Op::Const:
            e.imm = num();
            break;
        case Op::Var:
        case Op::StateRead:
            e.name = atom();
            break;
        case Op::StateWrite:
        case Op::Call:
            e.name = atom();
            while (peek() != ')' && peek() != '\0') e.args.push_back(expr(depth + 1));
            break;
        case Op::Trap:
        case Op::Undef:
        case Op::Poison:
            break;
        default:
            while (peek() != ')' && peek() != '\0') e.args.push_back(expr(depth + 1));
            break;
        }
        ws();
        if (pos_ >= s_.size() || s_[pos_] != ')')
            throw std::runtime_error("expected ')' in semantic expression");
        ++pos_;
        return e;
    }
};
inline SemExpr sexp_to_expr(std::string_view t) { return SexpParser(t).parse(); }

// --------------------------------------------------------------------------
// 10. SemanticModel — the authoritative database
// --------------------------------------------------------------------------
class SemanticModel {
public:
    SemanticModel() = default;
    SemanticModel(std::string name, Version v = kModelVersion)
        : name_(std::move(name)), version_(v) {}

    const std::string &name() const { return name_; }
    const Version &version() const { return version_; }
    const std::vector<OperationDecl> &operations() const { return ops_; }
    std::size_t size() const { return ops_.size(); }

    bool add_operation(OperationDecl op) {
        if (op.name.empty()) return false;
        for (const auto &o : ops_) if (o.name == op.name) return false;
        ops_.push_back(std::move(op));
        return true;
    }
    const OperationDecl *find(std::string_view name) const {
        for (const auto &o : ops_) if (o.name == name) return &o;
        return nullptr;
    }

    // Deterministic canonical structural form (stable across runs).
    std::string canonical_form() const {
        std::string r = std::string(kProtocol) + "|" + version_.to_string() +
                        "|" + name_ + "|";
        std::vector<std::string> chunks;
        for (const auto &o : ops_) chunks.push_back(operation_form(o));
        std::sort(chunks.begin(), chunks.end());
        for (const auto &c : chunks) r += c + ";";
        return r;
    }
    EntityId canonical_hash() const { return stable_id(canonical_form()); }

    // Deterministic JSON serialization / parsing (round-trip stable).
    std::string to_json() const {
        json::J root = json::J::O();
        root.obj.emplace_back("protocol", json::J::S(kProtocol));
        root.obj.emplace_back("version", json::J::S(version_.to_string()));
        root.obj.emplace_back("name", json::J::S(name_));
        json::J arr = json::J::A();
        for (const auto &o : ops_) arr.arr.push_back(operation_json(o));
        root.obj.emplace_back("operations", std::move(arr));
        return json::write(root);
    }
    static SemanticModel from_json(std::string_view text) {
        json::J root = json::parse(text);
        std::string proto = root.str("protocol");
        if (proto != kProtocol)
            throw std::runtime_error("not a dynamo.semantic-model/v1 document");
        SemanticModel m(root.str("name"), Version::parse(root.str("version", "1.0.0")));
        if (root.get("operations") && !root.array("operations"))
            throw std::runtime_error("operations must be an array");
        if (const auto *arr = root.array("operations")) {
            for (const auto &j : *arr) {
                auto op = operation_from_json(j);
                const std::string name = op.name;
                if (!m.add_operation(std::move(op)))
                    throw std::runtime_error("empty or duplicate operation name: " + name);
            }
        }
        return m;
    }

    // Structural + type validation (A01 extends with strict passes).
    ValidationReport validate() const;

private:
    std::string name_;
    Version version_ = kModelVersion;
    std::vector<OperationDecl> ops_;

    static std::string operation_form(const OperationDecl &o) {
        std::string r = o.name + "@" + o.introduced.to_string() + "#" +
                        o.representation + "(";
        for (const auto &a : o.operands) r += a.name + ":" + a.type.to_string() + ",";
        r += ")->(";
        for (const auto &a : o.results) r += a.name + ":" + a.type.to_string() + ",";
        r += "){";
        for (auto t : o.traits) r += std::string(trait_name(t)) + ",";
        r += "}" + o.effects.to_string() + "=" + expr_to_sexp(o.semantics);
        return r;
    }
    static json::J operand_json(const Operand &o) {
        json::J j = json::J::O();
        j.obj.emplace_back("name", json::J::S(o.name));
        j.obj.emplace_back("type", json::J::S(o.type.to_string()));
        return j;
    }
    static Operand operand_from_json(const json::J &j) {
        if (j.k != json::J::K::Obj)
            throw std::runtime_error("operand must be an object");
        if (const auto *type = j.get("type"); type && type->k != json::J::K::Str)
            throw std::runtime_error("operand type must be a string");
        return Operand{j.str("name"), type_from_string(j.str("type", "int:32"))};
    }
    static json::J operation_json(const OperationDecl &o) {
        json::J j = json::J::O();
        j.obj.emplace_back("name", json::J::S(o.name));
        j.obj.emplace_back("introduced", json::J::S(o.introduced.to_string()));
        j.obj.emplace_back("representation", json::J::S(o.representation));
        json::J ops = json::J::A(), res = json::J::A(), tr = json::J::A(),
                ef = json::J::A(), co = json::J::A();
        for (const auto &a : o.operands) ops.arr.push_back(operand_json(a));
        for (const auto &a : o.results) res.arr.push_back(operand_json(a));
        for (auto t : o.traits) tr.arr.push_back(json::J::S(std::string(trait_name(t))));
        for (auto e : {Effect::Pure, Effect::ReadsMemory, Effect::WritesMemory,
                       Effect::MayTrap, Effect::MayDiverge, Effect::Observable,
                       Effect::External, Effect::Control, Effect::StateRead,
                       Effect::StateWrite})
            if (o.effects.has(e)) ef.arr.push_back(json::J::S(std::string(effect_name(e))));
        for (const auto &c : o.constraints) co.arr.push_back(json::J::S(c.to_string()));
        j.obj.emplace_back("operands", std::move(ops));
        j.obj.emplace_back("results", std::move(res));
        j.obj.emplace_back("traits", std::move(tr));
        j.obj.emplace_back("effects", std::move(ef));
        j.obj.emplace_back("constraints", std::move(co));
        j.obj.emplace_back("semantics", json::J::S(expr_to_sexp(o.semantics)));
        return j;
    }
    static OperationDecl operation_from_json(const json::J &j) {
        if (j.k != json::J::K::Obj)
            throw std::runtime_error("operation must be an object");
        for (const char *field : {"operands", "results", "traits", "effects", "constraints"})
            if (j.get(field) && !j.array(field))
                throw std::runtime_error(std::string("operation ") + field + " must be an array");
        OperationDecl o;
        o.name = j.str("name");
        o.introduced = Version::parse(j.str("introduced", "1.0.0"));
        o.representation = j.str("representation", "custom");
        if (const auto *a = j.array("operands"))
            for (const auto &x : *a) o.operands.push_back(operand_from_json(x));
        if (const auto *a = j.array("results"))
            for (const auto &x : *a) o.results.push_back(operand_from_json(x));
        if (const auto *a = j.array("traits"))
            for (const auto &x : *a) {
                if (x.k != json::J::K::Str)
                    throw std::runtime_error("operation trait must be a string");
                auto t = trait_from_name(x.s);
                if (!t) throw std::runtime_error("unknown operation trait: " + x.s);
                o.traits.push_back(*t);
            }
        if (const auto *a = j.array("effects"))
            for (const auto &x : *a) {
                if (x.k != json::J::K::Str)
                    throw std::runtime_error("operation effect must be a string");
                auto e = effect_from_name(x.s);
                if (!e) throw std::runtime_error("unknown operation effect: " + x.s);
                o.effects.add(*e);
            }
        if (const auto *a = j.array("constraints"))
            for (const auto &x : *a) {
                if (x.k != json::J::K::Str)
                    throw std::runtime_error("operation constraint must be a string");
                o.constraints.push_back(parse_constraint(x.s));
            }
        o.semantics = sexp_to_expr(j.str("semantics", "(Undef 0)"));
        return o;
    }
    static TypeConstraint parse_constraint(std::string_view s) {
        auto p = s.find('(');
        if (p == std::string_view::npos || s.empty() || s.back() != ')')
            throw std::runtime_error("invalid constraint: " + std::string(s));
        std::string k = std::string(s.substr(0, p));
        std::vector<unsigned> ix;
        {
            auto body = s.substr(p + 1, s.size() - p - 2);
            std::size_t st = 0;
            while (st < body.size()) {
                auto c = body.find(',', st);
                auto tok = body.substr(st, c == std::string_view::npos ? c : c - st);
                unsigned v = 0;
                const auto [end, error] = std::from_chars(tok.data(), tok.data() + tok.size(), v);
                if (tok.empty() || error != std::errc{} || end != tok.data() + tok.size())
                    throw std::runtime_error("invalid constraint index: " + std::string(s));
                ix.push_back(v);
                if (c == std::string_view::npos) break;
                st = c + 1;
                if (st == body.size())
                    throw std::runtime_error("invalid constraint index: " + std::string(s));
            }
        }
        TypeConstraint c;
        if (k == "SameWidth") c.kind = TypeConstraint::Kind::SameWidth;
        else if (k == "Integer") c.kind = TypeConstraint::Kind::Integer;
        else if (k == "WidthIn") c.kind = TypeConstraint::Kind::WidthIn;
        else if (k == "Distinct") c.kind = TypeConstraint::Kind::Distinct;
        else if (k == "Equal") c.kind = TypeConstraint::Kind::Equal;
        else throw std::runtime_error("unknown constraint: " + k);
        c.indices = std::move(ix);
        return c;
    }
};

// --------------------------------------------------------------------------
// 11. Concrete evaluation (modular, UB-free, budgeted)
// --------------------------------------------------------------------------
struct Value {
    std::uint64_t bits = 0;
    unsigned width = 0;
};
// One committed write. Sequential evaluation records writes in program order;
// a simultaneous `Parallel` commit appends all of its writes together in
// deterministic key order (memory ascending, then slots lexicographically),
// which is not child order. The log is append-only for the state's lifetime:
// consumers that need "writes since a point" take an offset.
struct WriteRecord {
    bool is_memory = false;
    std::uint64_t address = 0;   // valid when is_memory
    std::string slot;            // valid when !is_memory
    std::uint64_t value = 0;
};
struct MachineState {
    std::map<std::uint64_t, std::uint64_t> memory;
    std::map<std::string, std::uint64_t> slots;
    std::vector<WriteRecord> write_log;
    bool trapped = false;
    std::string trap_reason;
    std::size_t steps = 0;
    std::size_t max_steps = 100000; // deterministic resource budget
    bool budget_exhausted = false;
    std::size_t call_depth = 0;
    std::size_t max_call_depth = 32;
    // docs/17 §15.3: set when a node outside the 1..64 value domain was
    // refused. It is NOT a trap (`trapped` stays false, no trap reason is
    // invented) and it is NOT undefinedness: it marks a malformed node. It is
    // sticky for the state's lifetime and `freeze` must not launder it into a
    // value, exactly as it must not launder a trap.
    bool width_refused = false;
};
struct EvalResult {
    bool defined = false;
    Value value;
};

inline std::int64_t sext_i64(std::uint64_t bits, unsigned w) {
    if (w == 0) return 0;
    if (w >= 64) return static_cast<std::int64_t>(bits);
    std::uint64_t m = mask_of(w);
    bits &= m;
    std::uint64_t sign = std::uint64_t{1} << (w - 1);
    if (bits & sign)
        return static_cast<std::int64_t>(bits | ~m);
    return static_cast<std::int64_t>(bits);
}

inline EvalResult eval(const SemExpr &e,
                       const std::map<std::string, Value> &env,
                       MachineState &st,
                       const SemanticModel *model = nullptr,
                       std::size_t depth = 0);

inline EvalResult eval_impl(const SemExpr &e,
                            const std::map<std::string, Value> &env,
                            MachineState &st,
                            const SemanticModel *model,
                            std::size_t depth) {
    if (st.trapped || st.budget_exhausted || st.width_refused) return {false, {}};
    if (++st.steps > st.max_steps) { st.budget_exhausted = true; return {false, {}}; }
    // WIDTH GATE (docs/17 §15.3). A node that produces a value of its own
    // declared width must declare 1..64. Outside that domain there is no value,
    // so the evaluator fails closed instead of inventing a width from the
    // operands (the historical O-9 behaviour: `(Shl 0 ...)` used to evaluate at
    // max(operand widths) here while the oracle returned undefined and the SMT
    // encoder refused the node). Ingestion already refuses such a node; this is
    // the defensive half for hand-built or stale-serialized trees.
    if (produces_declared_value(e.op) && !is_value_width(e.width)) {
        st.width_refused = true;
        return {false, {}};
    }
    auto defined = [&](std::uint64_t bits, unsigned w) -> EvalResult {
        return {true, Value{bits & mask_of(w), w}};
    };
    // Normative binary primitives. `width` is the OPERATION width (§1/§5/§15):
    // the node's declared width for arithmetic, bitwise, shift and division,
    // and max(operand widths) for comparisons. Semantics:
    //   * add/sub/mul/and/or/xor: modular (masked to width), no UB.
    //   * shl/lshr/ashr: SATURATING shift amount. The amount is
    //     `shift_amount(raw, width)` == `raw mod 2^width` — the SAME conversion
    //     every other operand gets (§13), never `raw mod width` and never the
    //     amount operand's own width. If s >= width the logical results are 0
    //     and the arithmetic result is the sign-fill (all ones for a negative
    //     value, 0 otherwise). Otherwise s is used directly (s < width <= 64 =>
    //     no C++ shift UB).
    //   * udiv/urem: divisor 0 traps; otherwise unsigned.
    //   * sdiv/srem: divisor 0 traps. Signed overflow (min/-1) is DEFINED:
    //     sdiv wraps to min, srem yields 0 (two's-complement modular; no UB,
    //     no trap) -- documented in docs/17-bitvector-semantics.md.
    auto bin = [&](std::uint64_t a, std::uint64_t raw_b, unsigned width) -> EvalResult {
        // `width` is 1..64 for every non-comparison caller (gated above). The
        // shift amount is converted here, once, through the shared helper.
        const std::uint64_t s = is_shift_op(e.op) ? shift_amount(raw_b, width) : raw_b;
        std::uint64_t r = 0;
        switch (e.op) {
        case Op::Add: r = a + raw_b; break;       // unsigned wrap, then mask
        case Op::Sub: r = a - raw_b; break;
        case Op::Mul: r = a * raw_b; break;
        case Op::And: r = a & raw_b; break;
        case Op::Or: r = a | raw_b; break;
        case Op::Xor: r = a ^ raw_b; break;
        case Op::Shl:
            r = shift_saturates(s, width) ? 0 : (a << static_cast<unsigned>(s));
            break;
        case Op::LShr:
            r = shift_saturates(s, width) ? 0 : (a >> static_cast<unsigned>(s));
            break;
        case Op::AShr: {
            const std::int64_t sx = sext_i64(a, width);
            if (shift_saturates(s, width))
                r = (sx < 0) ? mask_of(width) : 0;
            else
                r = static_cast<std::uint64_t>(sx >> static_cast<unsigned>(s));
            break;
        }
        case Op::UDiv:
            if (raw_b == 0) { st.trapped = true; st.trap_reason = "division by zero"; return {false, {}}; }
            r = a / raw_b; break;
        case Op::URem:
            if (raw_b == 0) { st.trapped = true; st.trap_reason = "division by zero"; return {false, {}}; }
            r = a % raw_b; break;
        case Op::SDiv: {
            std::int64_t sa = sext_i64(a, width), sb = sext_i64(raw_b, width);
            if (sb == 0) { st.trapped = true; st.trap_reason = "division by zero"; return {false, {}}; }
            const std::int64_t minw =
                (width >= 64) ? std::numeric_limits<std::int64_t>::min()
                              : -static_cast<std::int64_t>(std::uint64_t{1} << (width - 1));
            if (sa == minw && sb == -1) { r = static_cast<std::uint64_t>(minw); break; } // wrap
            r = static_cast<std::uint64_t>(sa / sb); break;
        }
        case Op::SRem: {
            std::int64_t sa = sext_i64(a, width), sb = sext_i64(raw_b, width);
            if (sb == 0) { st.trapped = true; st.trap_reason = "division by zero"; return {false, {}}; }
            const std::int64_t minw =
                (width >= 64) ? std::numeric_limits<std::int64_t>::min()
                              : -static_cast<std::int64_t>(std::uint64_t{1} << (width - 1));
            if (sa == minw && sb == -1) { r = 0; break; } // defined remainder
            r = static_cast<std::uint64_t>(sa % sb); break;
        }
        default: break;
        }
        return defined(r, width);
    };

    switch (e.op) {
    case Op::Const: return defined(static_cast<std::uint64_t>(e.imm), e.width);
    case Op::Var: {
        auto it = env.find(e.name);
        if (it == env.end()) return {false, {}};
        return {true, Value{it->second.bits & mask_of(e.width), e.width}};
    }
    case Op::StateRead: {
        // Reading a slot that was never written is UNDEFINED (conservative):
        // no state is manufactured for an unwritten location.
        auto it = st.slots.find(e.name);
        if (it == st.slots.end()) return {false, {}};
        return defined(it->second, e.width);
    }
    case Op::Trap:
        st.trapped = true; st.trap_reason = "explicit trap";
        return {false, {}};
    case Op::Undef:
    case Op::Poison:
        return {false, {}};
    case Op::Freeze: {
        auto a = eval_impl(e.args.at(0), env, st, model, depth + 1);
        // Freeze is the definition point for UNDEFINED/POISON, but it must not
        // launder a trap or budget exhaustion into a defined value: those are
        // execution failures, not nondeterministic values.
        if (st.trapped || st.budget_exhausted || st.width_refused) return {false, {}};
        // A statement has no value to define. Evaluating it may have committed
        // effects, but freeze must not manufacture a width-0 pseudo-value (it
        // would otherwise bypass the "value-less child" rule of Parallel).
        if (e.args.at(0).width == 0) return {false, {}};
        return defined(a.defined ? a.value.bits : 0, e.args.at(0).width);
    }
    case Op::Not: {
        auto a = eval_impl(e.args.at(0), env, st, model, depth + 1);
        if (!a.defined) return {false, {}};       // propagate undefined/poison
        return defined(~a.value.bits, e.width);
    }
    case Op::Neg: {
        auto a = eval_impl(e.args.at(0), env, st, model, depth + 1);
        if (!a.defined) return {false, {}};
        return defined(~a.value.bits + 1, e.width);
    }
    case Op::Zext: {
        auto a = eval_impl(e.args.at(0), env, st, model, depth + 1);
        if (!a.defined) return {false, {}};
        // zero-extension: keep the source's low `width` bits, widen to e.width.
        return defined(a.value.bits & mask_of(a.value.width), e.width);
    }
    case Op::Sext: {
        auto a = eval_impl(e.args.at(0), env, st, model, depth + 1);
        if (!a.defined) return {false, {}};
        // GENUINE sign-extension from the source width to e.width.
        return defined(static_cast<std::uint64_t>(sext_i64(a.value.bits, a.value.width)),
                       e.width);
    }
    case Op::Trunc: {
        auto a = eval_impl(e.args.at(0), env, st, model, depth + 1);
        if (!a.defined) return {false, {}};
        // truncation: keep the low e.width bits of the source.
        return defined(a.value.bits, e.width);
    }
    case Op::Bitcast: {
        auto a = eval_impl(e.args.at(0), env, st, model, depth + 1);
        if (!a.defined) return {false, {}};
        // reinterpretation: same low e.width bits, no numeric change.
        return defined(a.value.bits, e.width);
    }
    case Op::Select: {
        auto c = eval_impl(e.args.at(0), env, st, model, depth + 1);
        if (!c.defined) return {false, {}};
        return eval_impl(e.args.at(c.value.bits ? 1 : 2), env, st, model, depth + 1);
    }
    case Op::Load: {
        auto a = eval_impl(e.args.at(0), env, st, model, depth + 1);
        if (!a.defined) return {false, {}};
        auto it = st.memory.find(a.value.bits & mask_of(a.value.width));
        // Memory is zero-initialized (documented abstract-machine model).
        return defined(it == st.memory.end() ? 0 : it->second, e.width);
    }
    case Op::Store: {
        auto a = eval_impl(e.args.at(0), env, st, model, depth + 1);
        auto v = eval_impl(e.args.at(1), env, st, model, depth + 1);
        if (!a.defined || !v.defined) return {false, {}}; // do not commit undefined
        const std::uint64_t addr = a.value.bits & mask_of(a.value.width);
        const std::uint64_t val = v.value.bits & mask_of(v.value.width);
        st.memory[addr] = val;
        st.write_log.push_back(WriteRecord{true, addr, std::string{}, val});
        return {false, {}};
    }
    case Op::StateWrite: {
        auto v = eval_impl(e.args.at(0), env, st, model, depth + 1);
        if (!v.defined) return {false, {}}; // do not commit undefined
        const std::uint64_t val = v.value.bits & mask_of(v.value.width);
        st.slots[e.name] = val;
        st.write_log.push_back(WriteRecord{false, 0, e.name, val});
        return {false, {}};
    }
    case Op::Seq: {
        EvalResult last{false, {}};
        for (const auto &a : e.args) last = eval_impl(a, env, st, model, depth + 1);
        return last;
    }
    case Op::Parallel: {
        // Normative simultaneous-update semantics:
        //   * each child is evaluated EXACTLY ONCE against the same immutable
        //     pre-state snapshot (single evaluation, no double side effects);
        //   * shares the parent's step budget and trap/budget flags (the child's
        //     consumed steps are folded back into st.steps, cumulatively);
        //   * writes are captured per child and committed only if conflict-free;
        //     two children writing the same location to DIFFERENT values is a
        //     conflict -> explicit trap (fail-closed), no writes committed;
        //   * any trapped child traps the whole construct (no writes committed);
        //   * an undefined child result yields an undefined result.
        const auto pre_mem = st.memory;
        const auto pre_slots = st.slots;
        struct WSet {
            std::map<std::uint64_t, std::uint64_t> mem;
            std::map<std::string, std::uint64_t> slots;
        };
        std::vector<WSet> writes;
        std::vector<EvalResult> results;
        bool any_undef = false;
        for (const auto &child : e.args) {
            MachineState sub = st;       // inherits step counter + trap flags
            sub.memory = pre_mem;        // children read the pre-state
            sub.slots = pre_slots;
            const std::size_t before = sub.steps;
            const std::size_t log_before = sub.write_log.size();
            EvalResult r = eval_impl(child, env, sub, model, depth + 1);
            if (sub.steps > before) st.steps += (sub.steps - before); // shared budget
            if (sub.trapped) { st.trapped = true; st.trap_reason = sub.trap_reason; }
            if (sub.budget_exhausted) st.budget_exhausted = true;
            if (sub.width_refused) st.width_refused = true;
            results.push_back(r);
            if (!r.defined && !sub.trapped) any_undef = true;
            // Capture exactly the writes this child committed. The explicit log
            // records writes whose value equals the pre-state value, unlike a
            // state diff. Multiple writes to one location inside a single child
            // are sequential (not a conflict); the last value wins.
            WSet w;
            for (std::size_t i = log_before; i < sub.write_log.size(); ++i) {
                const WriteRecord &rec = sub.write_log[i];
                if (rec.is_memory) w.mem[rec.address] = rec.value;
                else w.slots[rec.slot] = rec.value;
            }
            writes.push_back(std::move(w));
            if (st.trapped || st.budget_exhausted) break;
        }
        if (st.trapped || st.budget_exhausted || st.width_refused) return {false, {}};
        std::map<std::uint64_t, std::uint64_t> mem_commit;
        std::map<std::string, std::uint64_t> slot_commit;
        for (const auto &w : writes) {
            for (const auto &kv : w.mem) {
                auto it = mem_commit.find(kv.first);
                if (it != mem_commit.end() && it->second != kv.second) {
                    st.trapped = true; st.trap_reason = "parallel write conflict";
                    return {false, {}};
                }
                mem_commit[kv.first] = kv.second;
            }
            for (const auto &kv : w.slots) {
                auto it = slot_commit.find(kv.first);
                if (it != slot_commit.end() && it->second != kv.second) {
                    st.trapped = true; st.trap_reason = "parallel write conflict";
                    return {false, {}};
                }
                slot_commit[kv.first] = kv.second;
            }
        }
        for (const auto &kv : mem_commit) {
            st.memory[kv.first] = kv.second;
            st.write_log.push_back(WriteRecord{true, kv.first, std::string{}, kv.second});
        }
        for (const auto &kv : slot_commit) {
            st.slots[kv.first] = kv.second;
            st.write_log.push_back(WriteRecord{false, 0, kv.first, kv.second});
        }
        if (any_undef) return {false, {}};
        return results.empty() ? EvalResult{false, {}} : results.back();
    }
    case Op::Call: {
        // max_call_depth bounds RECURSION, not AST depth: a deeply nested but
        // non-recursive expression must still evaluate. `call_depth` counts
        // active calls.
        if (!model || st.call_depth >= st.max_call_depth) return {false, {}};
        const OperationDecl *op = model->find(e.name);
        if (!op) return {false, {}};
        std::map<std::string, Value> local = env;
        for (std::size_t i = 0; i < op->operands.size() && i < e.args.size(); ++i) {
            auto a = eval_impl(e.args[i], env, st, model, depth + 1);
            if (!a.defined) return {false, {}}; // undefined argument => undefined call
            local[op->operands[i].name] = a.value;
        }
        st.call_depth++;
        auto r = eval_impl(op->semantics, local, st, model, depth + 1);
        st.call_depth--;
        return r;
    }
    default: break;
    }

    // Binary arithmetic / bitwise / comparisons.
    if (e.args.size() >= 2) {
        // Operate at the OPERATION width, NOT the result width (§1/§3/§15).
        // For a comparison the result width is typically 1 (a predicate);
        // masking operands to it would compare only the low bit(s) (the W01
        // defect, e.g. eq_i32(2,4)). `operation_width` and
        // `compare_operand_width` are the shared helpers every backend uses.
        const bool is_cmp = (e.op >= Op::Eq && e.op <= Op::SGE);
        unsigned ow = is_cmp ? compare_operand_width(e) : operation_width(e);
        auto a = eval_impl(e.args.at(0), env, st, model, depth + 1);
        if (!a.defined) return {false, {}};
        auto b = eval_impl(e.args.at(1), env, st, model, depth + 1);
        if (!b.defined) return {false, {}};
        // Only a comparison can still reach 0 here (degenerate width-0
        // operands); non-comparison nodes were gated on 1..64 above.
        if (ow == 0) ow = std::max(a.value.width, b.value.width);
        if (ow == 0) ow = 64;
        const std::uint64_t av = convert_to_width(a.value.bits, ow);
        const std::uint64_t bv = convert_to_width(b.value.bits, ow);
        const unsigned rw = (e.width == 0) ? 1u : e.width; // result/predicate width
        switch (e.op) {
        case Op::Add: case Op::Sub: case Op::Mul: case Op::And: case Op::Or:
        case Op::Xor: case Op::Shl: case Op::LShr: case Op::AShr:
        case Op::UDiv: case Op::URem: case Op::SDiv: case Op::SRem:
            // `ow` is the node width for a non-comparison node; `bin()` applies
            // `shift_amount` to the shift family (docs/17 §13, §15).
            return bin(av, bv, ow);
        case Op::Eq: return defined(av == bv ? 1 : 0, rw);
        case Op::Ne: return defined(av != bv ? 1 : 0, rw);
        case Op::ULT: return defined(av < bv ? 1 : 0, rw);
        case Op::ULE: return defined(av <= bv ? 1 : 0, rw);
        case Op::UGT: return defined(av > bv ? 1 : 0, rw);
        case Op::UGE: return defined(av >= bv ? 1 : 0, rw);
        case Op::SLT: return defined(sext_i64(av, ow) < sext_i64(bv, ow) ? 1 : 0, rw);
        case Op::SLE: return defined(sext_i64(av, ow) <= sext_i64(bv, ow) ? 1 : 0, rw);
        case Op::SGT: return defined(sext_i64(av, ow) > sext_i64(bv, ow) ? 1 : 0, rw);
        case Op::SGE: return defined(sext_i64(av, ow) >= sext_i64(bv, ow) ? 1 : 0, rw);
        default: break;
        }
    }
    return {false, {}};
}

inline EvalResult eval(const SemExpr &e,
                       const std::map<std::string, Value> &env,
                       MachineState &st,
                       const SemanticModel *model,
                       std::size_t depth) {
    return eval_impl(e, env, st, model, depth);
}

// --------------------------------------------------------------------------
// 12. op/effect name tables + validation + EffectSet::to_string
// --------------------------------------------------------------------------
inline std::string_view op_name(Op o) {
    switch (o) {
    case Op::Const: return "Const"; case Op::Var: return "Var";
    case Op::Add: return "Add"; case Op::Sub: return "Sub"; case Op::Mul: return "Mul";
    case Op::And: return "And"; case Op::Or: return "Or"; case Op::Xor: return "Xor";
    case Op::Shl: return "Shl"; case Op::LShr: return "LShr"; case Op::AShr: return "AShr";
    case Op::UDiv: return "UDiv"; case Op::URem: return "URem";
    case Op::SDiv: return "SDiv"; case Op::SRem: return "SRem";
    case Op::Not: return "Not"; case Op::Neg: return "Neg";
    case Op::Eq: return "Eq"; case Op::Ne: return "Ne";
    case Op::ULT: return "ULT"; case Op::ULE: return "ULE";
    case Op::UGT: return "UGT"; case Op::UGE: return "UGE";
    case Op::SLT: return "SLT"; case Op::SLE: return "SLE";
    case Op::SGT: return "SGT"; case Op::SGE: return "SGE";
    case Op::Select: return "Select";
    case Op::Zext: return "Zext"; case Op::Sext: return "Sext";
    case Op::Trunc: return "Trunc"; case Op::Bitcast: return "Bitcast";
    case Op::Load: return "Load"; case Op::Store: return "Store";
    case Op::StateRead: return "StateRead"; case Op::StateWrite: return "StateWrite";
    case Op::Seq: return "Seq"; case Op::Parallel: return "Parallel";
    case Op::Trap: return "Trap"; case Op::Undef: return "Undef";
    case Op::Poison: return "Poison"; case Op::Freeze: return "Freeze";
    case Op::Call: return "Call";
    }
    return "Undef";
}
inline std::optional<Op> op_from_name(std::string_view s) {
    static const std::pair<std::string_view, Op> table[] = {
        {"Const",Op::Const},{"Var",Op::Var},{"Add",Op::Add},{"Sub",Op::Sub},
        {"Mul",Op::Mul},{"And",Op::And},{"Or",Op::Or},{"Xor",Op::Xor},
        {"Shl",Op::Shl},{"LShr",Op::LShr},{"AShr",Op::AShr},{"UDiv",Op::UDiv},
        {"URem",Op::URem},{"SDiv",Op::SDiv},{"SRem",Op::SRem},{"Not",Op::Not},
        {"Neg",Op::Neg},{"Eq",Op::Eq},{"Ne",Op::Ne},{"ULT",Op::ULT},
        {"ULE",Op::ULE},{"UGT",Op::UGT},{"UGE",Op::UGE},{"SLT",Op::SLT},
        {"SLE",Op::SLE},{"SGT",Op::SGT},{"SGE",Op::SGE},{"Select",Op::Select},
        {"Zext",Op::Zext},{"Sext",Op::Sext},{"Trunc",Op::Trunc},
        {"Bitcast",Op::Bitcast},{"Load",Op::Load},{"Store",Op::Store},
        {"StateRead",Op::StateRead},{"StateWrite",Op::StateWrite},
        {"Seq",Op::Seq},{"Parallel",Op::Parallel},{"Trap",Op::Trap},
        {"Undef",Op::Undef},{"Poison",Op::Poison},{"Freeze",Op::Freeze},
        {"Call",Op::Call},
    };
    for (const auto &p : table) if (p.first == s) return p.second;
    return std::nullopt;
}
inline std::string_view effect_name(Effect e) {
    switch (e) {
    case Effect::None: return "None"; case Effect::Pure: return "Pure";
    case Effect::ReadsMemory: return "ReadsMemory";
    case Effect::WritesMemory: return "WritesMemory";
    case Effect::MayTrap: return "MayTrap"; case Effect::MayDiverge: return "MayDiverge";
    case Effect::Observable: return "Observable"; case Effect::External: return "External";
    case Effect::Control: return "Control"; case Effect::StateRead: return "StateRead";
    case Effect::StateWrite: return "StateWrite";
    }
    return "None";
}
inline std::optional<Effect> effect_from_name(std::string_view s) {
    if (s == "Pure") return Effect::Pure;
    if (s == "ReadsMemory") return Effect::ReadsMemory;
    if (s == "WritesMemory") return Effect::WritesMemory;
    if (s == "MayTrap") return Effect::MayTrap;
    if (s == "MayDiverge") return Effect::MayDiverge;
    if (s == "Observable") return Effect::Observable;
    if (s == "External") return Effect::External;
    if (s == "Control") return Effect::Control;
    if (s == "StateRead") return Effect::StateRead;
    if (s == "StateWrite") return Effect::StateWrite;
    return std::nullopt;
}
inline std::string EffectSet::to_string() const {
    std::string r;
    for (auto e : {Effect::Pure, Effect::ReadsMemory, Effect::WritesMemory,
                   Effect::MayTrap, Effect::MayDiverge, Effect::Observable,
                   Effect::External, Effect::Control, Effect::StateRead,
                   Effect::StateWrite})
        if (has(e)) r += std::string(effect_name(e)) + "|";
    return r.empty() ? "None" : r.substr(0, r.size() - 1);
}

inline ValidationReport SemanticModel::validate() const {
    ValidationReport rep;
    if (name_.empty())
        rep.issues.push_back({"$.name", "model name is empty", true});
    if (version_ != kModelVersion && !version_.compatible_with(kModelVersion))
        rep.issues.push_back({"$.version", "incompatible major version", true});
    std::set<std::string> seen;
    for (const auto &o : ops_) {
        const std::string w = "$.operations[" + o.name + "]";
        if (o.name.empty()) { rep.issues.push_back({w, "empty operation name", true}); continue; }
        if (!seen.insert(o.name).second)
            rep.issues.push_back({w, "duplicate operation name", true});
        if (o.results.empty() && o.effects.pure())
            rep.issues.push_back({w, "pure operation has no results", false});
        if (o.traits.empty() && !o.effects.pure())
            rep.issues.push_back({w, "effectful operation declares no traits", false});
        for (const auto &c : o.constraints) {
            for (unsigned ix : c.indices)
                if (ix >= o.operands.size())
                    rep.issues.push_back({w, "constraint index out of range", true});
        }
        // Width sanity on semantic expression leaves.
        if (o.semantics.width > 64)
            rep.issues.push_back({w, "result width exceeds 64 bits", true});
    }
    return rep;
}

// --------------------------------------------------------------------------
// 13. Shared resource budget, certificate and artifact (used by every facet)
// --------------------------------------------------------------------------
struct Budget {
    std::size_t max_steps = 1000000;      // evaluation/callback step ceiling
    std::size_t max_candidates = 100000; // synthesis/enumeration ceiling
    std::size_t max_nodes = 100000;      // expression/DAG node ceiling
    std::size_t max_depth = 32;          // recursion/call depth ceiling
    std::string to_string() const {
        return "steps=" + std::to_string(max_steps) +
               ",candidates=" + std::to_string(max_candidates) +
               ",nodes=" + std::to_string(max_nodes) +
               ",depth=" + std::to_string(max_depth);
    }
};

// Versioned, independently checkable proof / transformation certificate
// (instructions 42, 78). `evidence` is a deterministic function of the
// certificate's own verifiable fields, so a consumer can recompute it and
// reject tampering without trusting the producer.
struct Certificate {
    std::string protocol = "dynamo.certificate/v1";
    Version version = kModelVersion;
    std::string kind;              // equivalence|refinement|lowering|analysis|rewrite
    std::string subject;           // e.g. "wneg->neg"
    EntityId source_hash = 0;
    EntityId target_hash = 0;
    Verdict verdict = Verdict::Unknown;
    std::string evidence;          // deterministic, recomputable
    std::string solver;             // discharge backend or "reflexivity"/"canonicalization"
    std::vector<std::string> rules; // sound normalization/proof rules used

    static std::string compute_evidence(EntityId s, EntityId t, Verdict v,
                                        const std::string &subj,
                                        const std::vector<std::string> &rs) {
        std::string r = std::to_string(s) + "|" + std::to_string(t) + "|" +
                        std::string(to_string(v)) + "|" + subj;
        for (const auto &x : rs) r += "|" + x;
        return std::to_string(stable_id(r));
    }
    EntityId id() const { return stable_id(to_json()); }
    bool independently_checkable() const {
        return verdict != Verdict::Error &&
               evidence == compute_evidence(source_hash, target_hash, verdict,
                                            subject, rules);
    }
    bool is_proof() const { return is_proof_grade(verdict); }
    std::string to_json() const {
        json::J j = json::J::O();
        j.obj.emplace_back("protocol", json::J::S(protocol));
        j.obj.emplace_back("version", json::J::S(version.to_string()));
        j.obj.emplace_back("kind", json::J::S(kind));
        j.obj.emplace_back("subject", json::J::S(subject));
        j.obj.emplace_back("source_hash", json::J::I((long long)source_hash));
        j.obj.emplace_back("target_hash", json::J::I((long long)target_hash));
        j.obj.emplace_back("verdict", json::J::S(std::string(to_string(verdict))));
        j.obj.emplace_back("evidence", json::J::S(evidence));
        j.obj.emplace_back("solver", json::J::S(solver));
        json::J a = json::J::A();
        for (const auto &r : rules) a.arr.push_back(json::J::S(r));
        j.obj.emplace_back("rules", std::move(a));
        return json::write(j);
    }
    static Certificate from_json(std::string_view text) {
        json::J j = json::parse(text);
        Certificate c;
        c.protocol = j.str("protocol");
        c.version = Version::parse(j.str("version", "1.0.0"));
        c.kind = j.str("kind");
        c.subject = j.str("subject");
        c.source_hash = (EntityId)j.num("source_hash");
        c.target_hash = (EntityId)j.num("target_hash");
        c.verdict = verdict_from_string(j.str("verdict", "unknown"))
                        .value_or(Verdict::Unknown);
        c.evidence = j.str("evidence");
        c.solver = j.str("solver");
        if (const auto *a = j.array("rules"))
            for (const auto &x : *a)
                if (x.k == json::J::K::Str) c.rules.push_back(x.s);
        return c;
    }
};

// Typed artifact exchanged between pipeline stages (instruction 57).
struct Artifact {
    std::string id;
    std::string type;
    std::string payload_json;
    EntityId hash = 0;
    bool verified = false;
    std::string to_json() const {
        json::J j = json::J::O();
        j.obj.emplace_back("id", json::J::S(id));
        j.obj.emplace_back("type", json::J::S(type));
        j.obj.emplace_back("payload", json::J::S(payload_json));
        j.obj.emplace_back("hash", json::J::I((long long)hash));
        j.obj.emplace_back("verified", json::J::B(verified));
        return json::write(j);
    }
};

} // namespace sem
} // namespace dynamo

#endif // DYNAMO_SEMANTIC_HPP
