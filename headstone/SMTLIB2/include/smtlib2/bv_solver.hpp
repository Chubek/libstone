#pragma once
#include "elaboration.hpp"
#include "solver.hpp"
#include "bv_bitblast.hpp"
#include "bitvector.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace smtlib2::bv_solver {
/// @implstring Bounded decision procedure for the nullary Bool
/// (width 0) and bit-vector (width 1..64) fragment: binary, hexadecimal and
/// indexed literals (`(_ bvN w)` denotes N mod 2^w); the Core connectives with
/// their SMT-LIB arities and associativity (`=>` right-associative,
/// `and`/`or`/`xor` chainable, `=` and `distinct` chainable); `ite`; and the
/// unary, binary, comparison, `bvcomp`, `concat` and indexed (`extract`,
/// `zero_extend`, `sign_extend`, `repeat`, `rotate_left`, `rotate_right`)
/// fixed-size operations in `operators` and `indexeds`. Every width is derived
/// once and checked, so a term has exactly one sort or is rejected; there are
/// no implicit coercions and a width above 64 is refused rather than wrapped.
/// Division and remainder at a zero divisor follow the FixedSizeBitVectors
/// theory. `#b` and `#x` literals keep their exact digit-count width; `bvcomp`
/// requires equal-width BV operands and returns a width-1 BV. This QF_BV tape
/// admits only Bool and BitVec sorts: `bv2nat` returns Int and `(_ int2bv w)`
/// takes Int, so both conversions stay unsupported and do not compose with
/// the separate bounded QF_LIA fragment. Small searches use exhaustive
/// enumeration; wider searches use bounded bit-blasting and deterministic CDCL.
/// Both validate SAT witnesses against the source. Simultaneous `let` binds
/// strictly typed Bool/BV expressions and supports lexical shadowing. Search
/// and construction exhaustion produce unknown. The caller's max_bits remains
/// a separate cap on referenced bits (default 16). Quantifiers, non-BV
/// theories, definitions and the remaining indexed operators are unsupported.
/// The separate width_wide/check_wide/value_wide/literal_wide API supports
/// widths 1..128 with exact Integer models and source validation; those legacy
/// overloads keep that fixed 128-bit cap. The additive width_arbitrary/
/// value_arbitrary/literal_arbitrary/check_arbitrary API lifts the width cap to
/// arbitrary sizes governed by WideLimits (max_width, max_bits, max_work;
/// defaults 4096 / 65536 / 1e9, overridable) and the bounded Boolean backend:
/// multi-word bit-blasting handles any width up to the configured size limit,
/// a width above that limit is an `unsupported` Error (never a truncated
/// value), and exhausted size/work budgets return `unknown` (never a fabricated
/// sat/unsat). SatLimits overloads additionally cap source depth, gates and
/// CNF size. SAT search spends from the same structural budget as construction
/// and source replay, optionally capped further by SatLimits::max_work. SAT
/// models are always validated against the source. wide_max_width (128) and
/// wide_hard_max_width are the legacy cap and the internal unsigned-cast
/// ceiling respectively. The legacy uint64_t API remains limited to widths 1..64.
/// Session uses the arbitrary-width backend when required.
/// check_certified bit-blasts even small inputs and returns an optional CNF
/// refutation; the independent checker certifies CNF only, not its translation.
using Environment = std::map<std::string, unsigned>;
// Fixed cap of the legacy width_wide/value_wide/literal_wide/check_wide path.
inline constexpr unsigned wide_max_width = 128;
// Configurable size/work limits for the additive arbitrary-width API. A width
// above max_width is unsupported; exhausting max_bits or max_work (or the
// bounded Boolean backend) yields unknown, never a fabricated result.
struct WideLimits {
    std::size_t max_width = 4096;        // largest permitted width of any single bit-vector
    std::size_t max_bits  = 65536;       // total referenced input bits
    std::size_t max_work  = 1000000000;  // construction + search work budget (wide checks need room)
};
inline constexpr WideLimits wide_default_limits{};

// Optional per-check measurements, including source replay but not proof work.
struct WorkStatistics {
    std::size_t work = 0;
    std::size_t gates = 0;
    std::size_t cnf_variables = 0;
    std::size_t cnf_literals = 0;
};
// Internal ceiling that keeps the `unsigned` compile cap safe to compute; a
// width beyond it is always unsupported or budget-exhausted, never truncated.
inline constexpr std::size_t wide_hard_max_width = std::size_t{1} << 20;
using WideModel = std::map<std::string, Integer>;
using Model = std::map<std::string, std::uint64_t>;
struct Result {
    CheckResult status;
    Model model;
    std::string reason;
};

namespace detail {
enum class Op {
    constant, variable,
    // FixedSizeBitVectors, width preserving.
    neg, inv, add, sub, mul, band, bor, bxor,
    shl, lshr, ashr, udiv, urem, sdiv, srem, smod,
    // FixedSizeBitVectors, width changing.
    concat, comp, extract, zext, sext, repeat, rotl, rotr,
    // Comparisons, producing Bool.
    ult, ule, ugt, uge, slt, sle, sgt, sge,
    // Core, producing Bool.
    eq, ne, lnot, land, lor, lxor, implies, ite
};

// The sort rule an operator imposes on its operands. `equality` compares
// operands of either sort, provided every operand has the same one.
enum class Rule {
    bv_unary, bool_unary, bv_binary, bv_compare, bv_comp, bool_chain, equality,
    ite, concat, indexed
};

struct Operator {
    std::string_view name;
    Op op;
    unsigned min_args, max_args; // max_args == 0 admits any larger arity
    Rule rule;
};
inline constexpr Operator operators[] = {
    {"not", Op::lnot, 1, 1, Rule::bool_unary},
    {"and", Op::land, 2, 0, Rule::bool_chain},
    {"or", Op::lor, 2, 0, Rule::bool_chain},
    {"xor", Op::lxor, 2, 0, Rule::bool_chain},
    {"=>", Op::implies, 2, 0, Rule::bool_chain},
    {"=", Op::eq, 2, 0, Rule::equality},
    {"distinct", Op::ne, 2, 0, Rule::equality},
    {"ite", Op::ite, 3, 3, Rule::ite},
    {"bvnot", Op::inv, 1, 1, Rule::bv_unary},
    {"bvneg", Op::neg, 1, 1, Rule::bv_unary},
    {"bvand", Op::band, 2, 2, Rule::bv_binary},
    {"bvor", Op::bor, 2, 2, Rule::bv_binary},
    {"bvxor", Op::bxor, 2, 2, Rule::bv_binary},
    {"bvadd", Op::add, 2, 2, Rule::bv_binary},
    {"bvsub", Op::sub, 2, 2, Rule::bv_binary},
    {"bvmul", Op::mul, 2, 2, Rule::bv_binary},
    {"bvshl", Op::shl, 2, 2, Rule::bv_binary},
    {"bvlshr", Op::lshr, 2, 2, Rule::bv_binary},
    {"bvashr", Op::ashr, 2, 2, Rule::bv_binary},
    {"bvudiv", Op::udiv, 2, 2, Rule::bv_binary},
    {"bvurem", Op::urem, 2, 2, Rule::bv_binary},
    {"bvsdiv", Op::sdiv, 2, 2, Rule::bv_binary},
    {"bvsrem", Op::srem, 2, 2, Rule::bv_binary},
    {"bvsmod", Op::smod, 2, 2, Rule::bv_binary},
    {"bvcomp", Op::comp, 2, 2, Rule::bv_comp},
    {"bvult", Op::ult, 2, 2, Rule::bv_compare},
    {"bvule", Op::ule, 2, 2, Rule::bv_compare},
    {"bvugt", Op::ugt, 2, 2, Rule::bv_compare},
    {"bvuge", Op::uge, 2, 2, Rule::bv_compare},
    {"bvslt", Op::slt, 2, 2, Rule::bv_compare},
    {"bvsle", Op::sle, 2, 2, Rule::bv_compare},
    {"bvsgt", Op::sgt, 2, 2, Rule::bv_compare},
    {"bvsge", Op::sge, 2, 2, Rule::bv_compare},
    {"concat", Op::concat, 2, 2, Rule::concat}
};
inline const Operator* lookup(std::string_view name) {
    for (const auto& op : operators) if (op.name == name) return &op;
    return nullptr;
}

// Indexed identifiers are written (_ name index...). A decimal literal has the
// form (_ bv<numeral> <width>) and is resolved without an operand.
struct Indexed { std::string_view name; Op op; unsigned indices; };
inline constexpr Indexed indexeds[] = {
    {"extract", Op::extract, 2}, {"zero_extend", Op::zext, 1},
    {"sign_extend", Op::sext, 1}, {"repeat", Op::repeat, 1},
    {"rotate_left", Op::rotl, 1}, {"rotate_right", Op::rotr, 1}
};
inline const Indexed* lookup_indexed(std::string_view name) {
    for (const auto& op : indexeds) if (op.name == name) return &op;
    return nullptr;
}

// A width of zero denotes Bool. mask(0) is 1, so a Boolean value passing
// through a mask stays in {0,1}.
inline std::uint64_t mask(unsigned w) {
    if (w > 64) throw std::invalid_argument("unsupported BV width");
    return !w ? 1 : w == 64 ? UINT64_MAX : (std::uint64_t{1} << w) - 1;
}
inline std::uint64_t sign_bit(unsigned w) { return std::uint64_t{1} << (w - 1); }
inline bool is_negative(unsigned w, std::uint64_t v) { return (v & sign_bit(w)) != 0; }
inline std::uint64_t negate(unsigned w, std::uint64_t v) { return (0 - v) & mask(w); }

struct Instruction {
    Op op;
    unsigned arity, width; // width is the result's width
    std::uint64_t data;    // literal value, or the operator's evaluation parameter
    std::string name;      // canonical symbol name of a variable
    Integer wide_data{};    // exact literal for the wide API
};
using Program = std::vector<Instruction>;

inline Error fragment_error(Span span, std::string message,
                            ErrorCategory category = ErrorCategory::semantic) {
    return Error(span, std::move(message), category);
}

// Clamp a configured max_width to the internal ceiling so it is always safe to
// narrow to the `unsigned` cap used by compile/leaf/resolve/checked_width.
inline unsigned wide_cap(std::size_t max_width) {
    return static_cast<unsigned>(std::min(max_width, wide_hard_max_width));
}

inline bool is_word(const SExpr& e, std::string_view text) {
    return !e.is_list && e.atom == text;
}

inline Instruction leaf(const SExpr& e, const Environment& env, unsigned cap = 64) {
    if (!e.children.empty()) throw Error(e.span, "BV atom has children", ErrorCategory::syntax);
    unsigned w = 0;
    std::uint64_t n = 0;
    Integer exact;
    if (e.kind == TokenKind::binary || e.kind == TokenKind::hexadecimal) {
        const unsigned bits = e.kind == TokenKind::binary ? 1 : 4;
        if (e.atom.size() < 3 || e.atom.size() - 2 > cap / bits ||
            e.atom[0] != '#' || e.atom[1] != (bits == 1 ? 'b' : 'x'))
            throw Error(e.span, "BV literal width exceeds " + std::to_string(cap) + " bits", ErrorCategory::unsupported);
        for (std::size_t i = 2; i < e.atom.size(); ++i) {
            const auto c = e.atom[i];
            const unsigned d = c >= '0' && c <= '9' ? c - '0' :
                c >= 'a' && c <= 'f' ? c - 'a' + 10 :
                c >= 'A' && c <= 'F' ? c - 'A' + 10 : 16;
            if (d >= (1u << bits)) throw Error(e.span, "invalid BV literal digit");
            n = (n << bits) | d;
            exact = (exact << bits) + Integer(d);
            w += bits;
        }
    } else {
        auto key = bool_symbol(e);
        if (key == "true" || key == "false") n = key == "true";
        else {
            const auto it = env.find(key);
            if (it == env.end()) throw fragment_error(e.span, "unknown BV fragment symbol: " + key);
            if (it->second > cap) throw Error(e.span, "BV width exceeds " + std::to_string(cap) + " bits", ErrorCategory::unsupported);
            return {Op::variable, 0, it->second, 0, std::move(key)};
        }
    }
    if (!w) exact = Integer(n);
    return {Op::constant, 0, w, n, {}, std::move(exact)};
}

// A head after index resolution. `first`/`second` are the written indices;
// `param` is what evaluation needs, which depends on the operand width for
// `repeat` and the rotations, so sort checking fills it in.
struct Resolved {
    Op op;
    Rule rule;
    unsigned arity;
    std::uint64_t first = 0, second = 0, param = 0, value = 0, width = 0;
    Integer wide_value{};
};
inline unsigned index_numeral(const SExpr& e) {
    if (e.is_list || e.kind != TokenKind::numeral)
        throw Error(e.span, "expected a numeral index", ErrorCategory::syntax);
    unsigned n = 0;
    for (char c : e.atom) {
        const auto digit = static_cast<unsigned>(c - '0');
        if (n > (UINT32_MAX - digit) / 10) throw fragment_error(e.span, "BV index is too large");
        n = n * 10 + digit;
    }
    return n;
}

inline bool decimal_literal(std::string_view name, std::uint64_t& value) {
    if (name.size() < 3 || name[0] != 'b' || name[1] != 'v') return false;
    value = 0;
    for (char c : name.substr(2)) {
        if (c < '0' || c > '9') return false;
        const auto digit = static_cast<std::uint64_t>(c - '0');
        if (value > (UINT64_MAX - digit) / 10) return false;
        value = value * 10 + digit;
    }
    return true;
}

// Resolve (_ name index...) to an indexed operation or a decimal literal. The
// identifier is either a term head with `arity` arguments or, for a literal,
// the whole term.
inline Resolved resolve_indexed(const SExpr& term, const std::vector<SExpr>& h,
                                Span identifier, unsigned arity, unsigned cap = 64) {
    if (h.size() < 2 || !is_word(h[0], "_"))
        throw Error(identifier, "unsupported term head", ErrorCategory::syntax);
    const auto name = bool_elaboration::symbol_view(h[1], h[1].span);
    if (const auto* indexed = lookup_indexed(name)) {
        if (h.size() != indexed->indices + 2)
            throw fragment_error(identifier, "wrong number of indices for " + std::string(name));
        if (arity != 1) throw fragment_error(term.span, "wrong arity for " + std::string(name));
        Resolved out{indexed->op, Rule::indexed, arity};
        out.first = index_numeral(h[2]);
        if (indexed->indices == 2) out.second = index_numeral(h[3]);
        return out;
    }
    const bool decimal = name.size() >= 3 && name.substr(0, 2) == "bv" &&
        std::all_of(name.begin() + 2, name.end(), [](char c) { return c >= '0' && c <= '9'; });
    if (decimal) {
        if (h.size() != 3) throw fragment_error(identifier, "expected exactly one width for " + std::string(name));
        if (arity) throw fragment_error(term.span, "a bit-vector literal takes no arguments");
        const auto width = index_numeral(h[2]);
        if (!width) throw fragment_error(identifier, "bit-vector width must be positive");
        if (width > cap) throw Error(identifier, "BV width exceeds " + std::to_string(cap) + " bits", ErrorCategory::unsupported);
        // (_ bvN w) denotes N mod 2^w. Reduce one decimal digit at a time so
        // a huge numeral stays bounded by the declared width; leading zeros
        // are digits like any others. Truncate by a power of two, not by a
        // general division, and never reject N merely because it is large.
        Integer residue;
        for (char c : name.substr(2)) {
            residue = residue * Integer(10) + Integer(c - '0');
            if (residue.bit_length() > width)
                residue -= (residue >> width) << width;
        }
        Resolved out{Op::constant, Rule::indexed, 0};
        if (width <= 64 && !decimal_literal("bv" + residue.to_string(), out.value))
            throw std::logic_error("invalid BV literal residue");
        out.wide_value = std::move(residue);
        out.width = width;
        return out;
    }
    throw fragment_error(identifier, "unsupported indexed BV operator: " + std::string(name),
                         ErrorCategory::unsupported);
}

inline Resolved resolve(const SExpr& term, unsigned cap = 64) {
    if (term.children.empty()) throw Error(term.span, "empty BV application", ErrorCategory::syntax);
    const auto& head = term.children.front();
    const auto arity = static_cast<unsigned>(term.children.size() - 1);
    // A reserved `_` can only begin an indexed identifier used as a literal.
    if (is_word(head, "_")) return resolve_indexed(term, term.children, term.span, 0, cap);
    if (!head.is_list) {
        const auto name = bool_elaboration::symbol_view(head, head.span);
        const auto* op = lookup(name);
        if (!op) throw fragment_error(head.span, "unsupported BV fragment operator: " + std::string(name),
                                      ErrorCategory::unsupported);
        if (arity < op->min_args || (op->max_args && arity > op->max_args))
            throw fragment_error(term.span, "wrong arity for " + std::string(name));
        return {op->op, op->rule, arity};
    }
    return resolve_indexed(term, head.children, head.span, arity, cap);
}

// Apply the fragment's sort rules to one checked application and return the
// result width, or throw when an operand has the wrong sort. Shared with the
// independent witness walk so both agree on the fragment's typing.
inline unsigned checked_width(Resolved& r, const std::vector<unsigned>& widths, const SExpr& term, unsigned cap = 64) {
    if (r.op == Op::constant) return static_cast<unsigned>(r.width);
    auto operand = [&](unsigned i) { return term.children[i + 1].span; };
    auto require_bv = [&](unsigned i) {
        if (!widths[i]) throw fragment_error(operand(i), "expected a bit-vector operand");
    };
    auto require_bool = [&](unsigned i) {
        if (widths[i]) throw fragment_error(operand(i), "expected a Boolean operand");
    };
    auto same = [&](unsigned i) {
        if (widths[i] != widths[0]) throw fragment_error(operand(i), "operand widths differ");
    };
    switch (r.rule) {
    case Rule::bv_unary:
        require_bv(0);
        return widths[0];
    case Rule::bool_unary:
        require_bool(0);
        return 0;
    case Rule::bv_binary:
        require_bv(0);
        same(1);
        return widths[0];
    case Rule::bv_compare:
        require_bv(0);
        same(1);
        // The result is Bool, so signed comparison keeps the operand width.
        r.param = widths[0];
        return 0;
    case Rule::bv_comp:
        require_bv(0);
        same(1);
        return 1;
    case Rule::bool_chain:
        for (unsigned i = 0; i < r.arity; ++i) require_bool(i);
        return 0;
    case Rule::equality:
        for (unsigned i = 1; i < r.arity; ++i) same(i);
        return 0;
    case Rule::ite:
        require_bool(0);
        if (widths[2] != widths[1]) throw fragment_error(operand(2), "ite branches have different sorts");
        return widths[1];
    case Rule::concat:
        require_bv(0);
        require_bv(1);
        if (widths[0] + widths[1] > cap) throw Error(term.span, "BV width exceeds " + std::to_string(cap) + " bits", ErrorCategory::unsupported);
        r.param = widths[1];
        return widths[0] + widths[1];
    case Rule::indexed:
        break;
    }
    require_bv(0);
    const auto source = widths[0];
    switch (r.op) {
    case Op::extract:
        if (r.first >= source || r.second > r.first)
            throw fragment_error(operand(0), "extract indices are out of range");
        r.param = r.second;
        return static_cast<unsigned>(r.first - r.second + 1);
    case Op::zext:
    case Op::sext:
        if (r.first > cap - source) throw Error(term.span, "BV width exceeds " + std::to_string(cap) + " bits", ErrorCategory::unsupported);
        r.param = r.first;
        return static_cast<unsigned>(source + r.first);
    case Op::repeat:
        if (!r.first) throw fragment_error(term.span, "repeat count must be positive");
        if (r.first > cap / source) throw Error(term.span, "BV width exceeds " + std::to_string(cap) + " bits", ErrorCategory::unsupported);
        r.param = source;
        return static_cast<unsigned>(source * r.first);
    case Op::rotl:
    case Op::rotr:
        r.param = r.first % source;
        return source;
    default:
        break;
    }
    throw std::logic_error("unreachable indexed BV operator");
}

// Every instruction is constrained in both directions by the tape: operands
// precede the operator, and v[0] is the first written operand.
inline std::uint64_t apply(Op op, unsigned width, std::uint64_t param,
                           const std::uint64_t* v, unsigned n) {
    const auto m = mask(width);
    // Comparisons have a Bool result, so they carry the operand width instead.
    const auto operand = static_cast<unsigned>(param);
    switch (op) {
    case Op::neg: return negate(width, v[0]);
    case Op::inv: return ~v[0] & m;
    case Op::add: return (v[0] + v[1]) & m;
    case Op::sub: return (v[0] - v[1]) & m;
    case Op::mul: return (v[0] * v[1]) & m;
    case Op::band: return v[0] & v[1];
    case Op::bor: return v[0] | v[1];
    case Op::bxor: return v[0] ^ v[1];
    case Op::shl: return v[1] >= width ? 0 : (v[0] << v[1]) & m;
    case Op::lshr: return v[1] >= width ? 0 : v[0] >> v[1];
    case Op::ashr: {
        if (v[1] >= width) return is_negative(width, v[0]) ? m : 0;
        const auto shift = static_cast<unsigned>(v[1]);
        return (v[0] >> shift) | (is_negative(width, v[0]) ? m & ~(m >> shift) : 0);
    }
    case Op::udiv: return v[1] == 0 ? m : v[0] / v[1];
    case Op::urem: return v[1] == 0 ? v[0] : v[0] % v[1];
    case Op::sdiv: {
        if (v[1] == 0) return is_negative(width, v[0]) ? 1 : m;
        const auto a = is_negative(width, v[0]) ? negate(width, v[0]) : v[0];
        const auto b = is_negative(width, v[1]) ? negate(width, v[1]) : v[1];
        const auto quotient = a / b;
        return is_negative(width, v[0]) != is_negative(width, v[1]) ? negate(width, quotient) : quotient;
    }
    case Op::srem: {
        if (v[1] == 0) return v[0];
        const auto a = is_negative(width, v[0]) ? negate(width, v[0]) : v[0];
        const auto b = is_negative(width, v[1]) ? negate(width, v[1]) : v[1];
        const auto remainder = a % b;
        return is_negative(width, v[0]) ? negate(width, remainder) : remainder;
    }
    case Op::smod: {
        // The nonzero remainder takes the dividend's sign; smod takes the divisor's.
        const auto remainder = apply(Op::srem, width, param, v, n);
        if (remainder && is_negative(width, v[0]) != is_negative(width, v[1]))
            return (remainder + v[1]) & m;
        return remainder;
    }
    case Op::concat: return ((v[0] << param) | v[1]) & m;
    case Op::comp: return v[0] == v[1];
    case Op::extract: return (v[0] >> param) & m;
    case Op::zext: return v[0];
    case Op::sext: {
        const auto source = static_cast<unsigned>(width - param);
        return is_negative(source, v[0]) ? v[0] | (m ^ mask(source)) : v[0];
    }
    case Op::repeat: {
        const auto source = static_cast<unsigned>(param);
        std::uint64_t result = 0;
        for (unsigned i = 0; i < width / source; ++i) result |= v[0] << (i * source);
        return result & m;
    }
    case Op::rotl: return param ? ((v[0] << param) | (v[0] >> (width - param))) & m : v[0];
    case Op::rotr: return param ? ((v[0] >> param) | (v[0] << (width - param))) & m : v[0];
    case Op::ult: return v[0] < v[1];
    case Op::ule: return v[0] <= v[1];
    case Op::ugt: return v[0] > v[1];
    case Op::uge: return v[0] >= v[1];
    case Op::slt: return (v[0] ^ sign_bit(operand)) < (v[1] ^ sign_bit(operand));
    case Op::sle: return (v[0] ^ sign_bit(operand)) <= (v[1] ^ sign_bit(operand));
    case Op::sgt: return (v[0] ^ sign_bit(operand)) > (v[1] ^ sign_bit(operand));
    case Op::sge: return (v[0] ^ sign_bit(operand)) >= (v[1] ^ sign_bit(operand));
    case Op::lnot: return !v[0];
    case Op::land: {
        for (unsigned i = 0; i < n; ++i) if (!v[i]) return 0;
        return 1;
    }
    case Op::lor: {
        for (unsigned i = 0; i < n; ++i) if (v[i]) return 1;
        return 0;
    }
    case Op::lxor: {
        unsigned parity = 0;
        for (unsigned i = 0; i < n; ++i) parity ^= v[i] != 0;
        return parity;
    }
    case Op::implies: {
        // Right-associative: (=> a b c) is !a || !b || c.
        for (unsigned i = 0; i + 1 < n; ++i) if (!v[i]) return 1;
        return v[n - 1] != 0;
    }
    case Op::eq: {
        for (unsigned i = 1; i < n; ++i) if (v[i] != v[0]) return 0;
        return 1;
    }
    case Op::ne: {
        for (unsigned i = 0; i < n; ++i)
            for (unsigned j = i + 1; j < n; ++j)
                if (v[i] == v[j]) return 0;
        return 1;
    }
    case Op::ite: return v[0] ? v[1] : v[2];
    default: break;
    }
    throw std::logic_error("invalid BV operator");
}

struct LocalProgram { unsigned width; Program program; };
using LocalPrograms = std::map<std::string, LocalProgram>;

inline unsigned compile(const SExpr& e, const Environment& env, Program& p,
                        unsigned depth = 0, sat_detail::WorkBudget* work = nullptr,
                        const LocalPrograms* locals = nullptr, unsigned cap = 64,
                        bool emit_code = true, std::size_t max_depth = sat_detail::safe_depth) {
    if (depth > max_depth)
        throw Error(e.span, "BV depth limit", ErrorCategory::resource_limit);
    if (depth > 256)
        throw Error(e.span, "BV expression limit exceeded", ErrorCategory::resource_limit);
    if (work && !work->spend())
        throw Error(e.span, "BV work limit", ErrorCategory::resource_limit);
    auto emit = [&](Instruction instruction) {
        if (!emit_code) return;
        // Check at emission: a child may have filled the program while its
        // parent's instruction was still pending.
        if (p.size() >= 65536)
            throw Error(e.span, "BV expression limit exceeded", ErrorCategory::resource_limit);
        p.push_back(std::move(instruction));
    };
    if (!e.is_list) {
        if (locals && (e.kind == TokenKind::atom || e.kind == TokenKind::quoted_symbol)) {
            const auto found = locals->find(bool_symbol(e));
            if (found != locals->end()) {
                if (!e.children.empty()) throw Error(e.span, "BV atom has children", ErrorCategory::syntax);
                if (found->second.program.size() > 65536 - p.size())
                    throw Error(e.span, "BV expression limit exceeded", ErrorCategory::resource_limit);
                if (work && !work->spend(found->second.program.size()))
                    throw Error(e.span, "BV work limit", ErrorCategory::resource_limit);
                p.insert(p.end(), found->second.program.begin(), found->second.program.end());
                return found->second.width;
            }
        }
        auto inst = leaf(e, env, cap);
        const auto w = inst.width;
        emit(std::move(inst));
        return w;
    }
    if (!e.atom.empty()) throw Error(e.span, "BV application has atom payload", ErrorCategory::syntax);
    if (e.children.empty()) throw Error(e.span, "empty BV application");
    if (is_word(e.children[0], "let") && e.children[0].kind != TokenKind::quoted_symbol) {
        if (e.children.size() != 3 || !e.children[1].is_list || e.children[1].children.empty())
            throw Error(e.span, "expected (let ((symbol term) ...) term)", ErrorCategory::syntax);
        LocalPrograms nested = locals ? *locals : LocalPrograms{};
        LocalPrograms additions;
        for (const auto& binding : e.children[1].children) {
            if (work && !work->spend())
                throw Error(binding.span, "BV work limit", ErrorCategory::resource_limit);
            if (!binding.is_list || binding.children.size() != 2)
                throw Error(binding.span, "expected (symbol term) binding", ErrorCategory::syntax);
            auto name = bool_symbol(binding.children[0]);
            if (is_bool_builtin(name) || lookup(name))
                throw fragment_error(binding.span, "cannot bind theory symbol: " + name);
            if (additions.count(name)) throw fragment_error(binding.span, "duplicate let binding: " + name);
            LocalProgram local;
            local.width = compile(binding.children[1], env, local.program, depth + 1, work, locals, cap, emit_code, max_depth);
            if (work && !work->spend(local.program.size()))
                throw Error(binding.span, "BV work limit", ErrorCategory::resource_limit);
            additions.emplace(std::move(name), std::move(local));
        }
        for (auto& entry : additions) nested.insert_or_assign(entry.first, std::move(entry.second));
        return compile(e.children[2], env, p, depth + 1, work, &nested, cap, emit_code, max_depth);
    }
    auto resolved = resolve(e, cap);
    std::vector<unsigned> widths;
    widths.reserve(resolved.arity);
    for (unsigned i = 1; i <= resolved.arity; ++i)
        widths.push_back(compile(e.children[i], env, p, depth + 1, work, locals, cap, emit_code, max_depth));
    const auto out = checked_width(resolved, widths, e, cap);
    if (resolved.op == Op::constant) emit({Op::constant, 0, out, resolved.value, {}, resolved.wide_value});
    else emit({resolved.op, resolved.arity, out, resolved.param, {}});
    return out;
}

inline std::uint64_t binding(const Instruction& i, const Model& model) {
    const auto n = model.at(i.name);
    if (n > mask(i.width)) throw std::invalid_argument("out-of-sort BV model binding");
    return n;
}

inline std::uint64_t run(const Program& p, const Model& model, std::vector<std::uint64_t>& stack) {
    stack.clear();
    for (const auto& i : p) {
        if (i.op == Op::constant) { stack.push_back(i.data); continue; }
        if (i.op == Op::variable) {
            stack.push_back(binding(i, model));
            continue;
        }
        if (i.arity > stack.size()) throw std::logic_error("BV tape underflow");
        const auto base = stack.size() - i.arity;
        const auto result = apply(i.op, i.width, i.data, stack.data() + base, i.arity);
        stack.resize(base);
        stack.push_back(result);
    }
    if (stack.size() != 1) throw std::logic_error("BV tape did not produce one value");
    return stack.back();
}

struct TypedValue {
    unsigned width = 0;
    std::uint64_t value = 0;
};

// Walk the already checked source rather than rerunning the compiled tape:
// verify lowering, widths and operand order independently of the stack machine.
// The prior compilation also bounds the recursion depth.
using LocalValues = std::map<std::string, TypedValue>;
inline bool evaluate_source(const SExpr& e, const Environment& env, const Model& model,
                            TypedValue& out, sat_detail::WorkBudget& work,
                            const LocalValues* locals = nullptr) {
    if (!work.spend()) return false;
    if (!e.is_list) {
        if (locals && (e.kind == TokenKind::atom || e.kind == TokenKind::quoted_symbol)) {
            const auto found = locals->find(bool_symbol(e));
            if (found != locals->end()) { out = found->second; return true; }
        }
        const auto i = leaf(e, env);
        out = {i.width, i.op == Op::variable ? binding(i, model) : i.data};
        return true;
    }
    if (!e.children.empty() && is_word(e.children[0], "let") && e.children[0].kind != TokenKind::quoted_symbol) {
        LocalValues nested = locals ? *locals : LocalValues{};
        LocalValues additions;
        for (const auto& binding : e.children[1].children) {
            if (!work.spend()) return false;
            TypedValue value;
            if (!evaluate_source(binding.children[1], env, model, value, work, locals)) return false;
            additions.emplace(bool_symbol(binding.children[0]), value);
        }
        for (const auto& entry : additions) nested.insert_or_assign(entry.first, entry.second);
        return evaluate_source(e.children[2], env, model, out, work, &nested);
    }
    auto resolved = resolve(e);
    std::vector<std::uint64_t> values;
    std::vector<unsigned> widths;
    values.reserve(resolved.arity);
    widths.reserve(resolved.arity);
    for (unsigned i = 1; i <= resolved.arity; ++i) {
        TypedValue operand;
        if (!evaluate_source(e.children[i], env, model, operand, work, locals)) return false;
        values.push_back(operand.value);
        widths.push_back(operand.width);
    }
    const auto width = checked_width(resolved, widths, e);
    out = {width, resolved.op == Op::constant ? resolved.value
                                             : apply(resolved.op, width, resolved.param,
                                                     values.data(), resolved.arity)};
    return true;
}
struct WideValue { unsigned width = 0; Integer value{}; };
using WideLocals = std::map<std::string, WideValue>;

// Evaluate the checked source independently of the bit-blasted tape.
inline bool evaluate_wide(const SExpr& e, const Environment& env, const WideModel& model,
                          WideValue& out, sat_detail::WorkBudget& work,
                          const WideLocals* locals = nullptr, unsigned cap = wide_max_width) {
    if (!work.spend()) return false;
    if (!e.is_list) {
        if (locals && (e.kind == TokenKind::atom || e.kind == TokenKind::quoted_symbol)) {
            const auto found = locals->find(bool_symbol(e));
            if (found != locals->end()) { out = found->second; return true; }
        }
        const auto i = leaf(e, env, cap);
        out.width = i.width;
        out.value = i.op == Op::variable ? model.at(i.name) : i.wide_data;
        if (out.value.negative() || out.value.bit_length() > (out.width ? out.width : 1))
            throw std::invalid_argument("out-of-sort BV model binding");
        return true;
    }
    if (!e.children.empty() && is_word(e.children[0], "let") && e.children[0].kind != TokenKind::quoted_symbol) {
        WideLocals nested = locals ? *locals : WideLocals{}, additions;
        for (const auto& binding : e.children[1].children) {
            if (!work.spend()) return false;
            WideValue value;
            if (!evaluate_wide(binding.children[1], env, model, value, work, locals, cap)) return false;
            additions.emplace(bool_symbol(binding.children[0]), std::move(value));
        }
        for (const auto& entry : additions) nested.insert_or_assign(entry.first, entry.second);
        return evaluate_wide(e.children[2], env, model, out, work, &nested, cap);
    }
    auto r = resolve(e, cap);
    std::vector<WideValue> a;
    std::vector<unsigned> widths;
    for (unsigned i = 1; i <= r.arity; ++i) {
        WideValue v;
        if (!evaluate_wide(e.children[i], env, model, v, work, locals, cap)) return false;
        widths.push_back(v.width);
        a.push_back(std::move(v));
    }
    out.width = checked_width(r, widths, e, cap);
    if (r.op == Op::constant) { out.value = r.wide_value; return true; }
    const auto truth = [&](unsigned i) { return !a[i].value.is_zero(); };
    const auto bv = [&](unsigned i) { return BitVector(a[i].width, a[i].value); };
    const auto set = [&](bool b) { out.value = Integer(b ? 1 : 0); };
    switch (r.op) {
    case Op::neg: out.value = (-bv(0)).unsigned_value(); break;
    case Op::inv: out.value = (~bv(0)).unsigned_value(); break;
    case Op::add: out.value = (bv(0) + bv(1)).unsigned_value(); break;
    case Op::sub: out.value = (bv(0) - bv(1)).unsigned_value(); break;
    case Op::mul: out.value = (bv(0) * bv(1)).unsigned_value(); break;
    case Op::band: out.value = (bv(0) & bv(1)).unsigned_value(); break;
    case Op::bor: out.value = (bv(0) | bv(1)).unsigned_value(); break;
    case Op::bxor: out.value = (bv(0) ^ bv(1)).unsigned_value(); break;
    case Op::shl: out.value = bv(0).shl(bv(1)).unsigned_value(); break;
    case Op::lshr: out.value = bv(0).lshr(bv(1)).unsigned_value(); break;
    case Op::ashr: out.value = bv(0).ashr(bv(1)).unsigned_value(); break;
    case Op::udiv: out.value = bv(0).udiv(bv(1)).unsigned_value(); break;
    case Op::urem: out.value = bv(0).urem(bv(1)).unsigned_value(); break;
    case Op::sdiv: out.value = bv(0).sdiv(bv(1)).unsigned_value(); break;
    case Op::srem: out.value = bv(0).srem(bv(1)).unsigned_value(); break;
    case Op::smod: out.value = bv(0).smod(bv(1)).unsigned_value(); break;
    case Op::concat: out.value = bv(0).concat(bv(1)).unsigned_value(); break;
    case Op::extract: out.value = bv(0).extract(r.first, r.second).unsigned_value(); break;
    case Op::zext: out.value = a[0].value; break;
    case Op::sext: out.value = BitVector(out.width, bv(0).signed_value()).unsigned_value(); break;
    case Op::repeat:
        out.value = Integer{};
        for (unsigned i = 0; i < r.first; ++i) out.value = (out.value << a[0].width) + a[0].value;
        break;
    case Op::rotl: case Op::rotr: {
        const auto n = static_cast<unsigned>(r.param), w = a[0].width;
        if (!n) out.value = a[0].value;
        else if (r.op == Op::rotl) out.value = BitVector(w, (a[0].value << n) + (a[0].value >> (w - n))).unsigned_value();
        else out.value = BitVector(w, (a[0].value >> n) + (a[0].value << (w - n))).unsigned_value();
        break;
    }
    case Op::comp: set(bv(0) == bv(1)); break;
    case Op::ult: set(bv(0).unsigned_compare(bv(1)) < 0); break;
    case Op::ule: set(bv(0).unsigned_compare(bv(1)) <= 0); break;
    case Op::ugt: set(bv(0).unsigned_compare(bv(1)) > 0); break;
    case Op::uge: set(bv(0).unsigned_compare(bv(1)) >= 0); break;
    case Op::slt: set(bv(0).signed_compare(bv(1)) < 0); break;
    case Op::sle: set(bv(0).signed_compare(bv(1)) <= 0); break;
    case Op::sgt: set(bv(0).signed_compare(bv(1)) > 0); break;
    case Op::sge: set(bv(0).signed_compare(bv(1)) >= 0); break;
    case Op::lnot: set(!truth(0)); break;
    case Op::land: { bool v = true; for (unsigned i = 0; i < r.arity; ++i) v &= truth(i); set(v); break; }
    case Op::lor: { bool v = false; for (unsigned i = 0; i < r.arity; ++i) v |= truth(i); set(v); break; }
    case Op::lxor: { bool v = false; for (unsigned i = 0; i < r.arity; ++i) v ^= truth(i); set(v); break; }
    case Op::implies: { bool v = truth(r.arity - 1); for (unsigned i = r.arity - 1; i-- > 0;) v = !truth(i) || v; set(v); break; }
    case Op::eq: { bool v = true; for (unsigned i = 1; i < r.arity; ++i) v &= a[0].value == a[i].value; set(v); break; }
    case Op::ne: { bool v = true; for (unsigned i = 0; i < r.arity; ++i) for (unsigned j = 0; j < i; ++j) v &= a[i].value != a[j].value; set(v); break; }
    case Op::ite: out.value = a[truth(0) ? 1 : 2].value; break;
    default: throw std::logic_error("invalid BV operator");
    }
    return true;
}
// Translate a type-checked postfix tape into Boolean gates. No unchecked
// source is interpreted here; the source walk validates every SAT witness.
inline bool blast(const Program& p, BitBlast& b) {
    using Word = BitBlast::Word;
    std::vector<Word> stack;
    for (const auto& i : p) {
        const auto size = i.width ? i.width : 1;
        if (!b.spend(size)) return false;
        if (i.op == Op::constant || i.op == Op::variable) {
            Word w;
            for (unsigned bit = 0; bit < size; ++bit)
                w.push_back(i.op == Op::constant ? (i.wide_data.test_bit(bit) ? 1 : -1)
                                                : b.input(i.name, bit));
            if (!b.ok()) return false;
            stack.push_back(std::move(w));
            continue;
        }
        if (i.arity > stack.size()) return false;
        const auto base = stack.size() - i.arity;
        std::vector<Word> a;
        a.reserve(i.arity);
        for (auto j = base; j < stack.size(); ++j) a.push_back(std::move(stack[j]));
        stack.resize(base);
        Word out;
        switch (i.op) {
        case Op::inv: out = b.invert(a[0]); break;
        case Op::neg: out = b.neg(a[0]); break;
        case Op::add: out = b.add(a[0], a[1]); break;
        case Op::sub: out = b.add(a[0], b.invert(a[1]), 1); break;
        case Op::mul: out = b.multiply(a[0], a[1]); break;
        case Op::band: case Op::bor: case Op::bxor:
            for (unsigned j = 0; j < size; ++j)
                out.push_back(i.op == Op::band ? b.land(a[0][j], a[1][j]) :
                              i.op == Op::bor ? b.lor(a[0][j], a[1][j]) : b.lxor(a[0][j], a[1][j]));
            break;
        case Op::shl: case Op::lshr: case Op::ashr:
            out = b.shift(a[0], a[1], i.op == Op::shl, i.op == Op::ashr); break;
        case Op::udiv: case Op::urem: {
            auto qr = b.divide(a[0], a[1]);
            out = i.op == Op::udiv ? std::move(qr.first) : std::move(qr.second);
            break;
        }
        case Op::sdiv: case Op::srem: case Op::smod: {
            const auto sa = a[0].back(), sb = a[1].back();
            auto x = b.choose(sa, b.neg(a[0]), a[0]);
            auto y = b.choose(sb, b.neg(a[1]), a[1]);
            auto qr = b.divide(x, y);
            if (i.op == Op::sdiv) out = b.choose(b.lxor(sa, sb), b.neg(qr.first), qr.first);
            else {
                out = b.choose(sa, b.neg(qr.second), qr.second);
                if (i.op == Op::smod) {
                    const auto nonzero = -b.equal(out, Word(out.size(), -1));
                    out = b.choose(b.land(nonzero, b.lxor(sa, sb)), b.add(out, a[1]), out);
                }
            }
            break;
        }
        case Op::concat:
            out = a[1]; out.insert(out.end(), a[0].begin(), a[0].end()); break;
        case Op::extract:
            out.assign(a[0].begin() + static_cast<std::ptrdiff_t>(i.data),
                       a[0].begin() + static_cast<std::ptrdiff_t>(i.data + size)); break;
        case Op::zext: case Op::sext:
            out = a[0]; out.resize(size, i.op == Op::zext ? -1 : out.back()); break;
        case Op::repeat:
            while (out.size() < size) out.insert(out.end(), a[0].begin(), a[0].end());
            break;
        case Op::rotl: case Op::rotr:
            for (unsigned j = 0; j < size; ++j)
                out.push_back(a[0][i.op == Op::rotl ? (j + size - i.data) % size : (j + i.data) % size]);
            break;
        case Op::comp: out = {b.equal(a[0], a[1])}; break;
        case Op::ult: case Op::ule: case Op::ugt: case Op::uge:
        case Op::slt: case Op::sle: case Op::sgt: case Op::sge: {
            auto x = a[0], y = a[1];
            if (i.op == Op::slt || i.op == Op::sle || i.op == Op::sgt || i.op == Op::sge) {
                x.back() = -x.back(); y.back() = -y.back();
            }
            const bool greater = i.op == Op::ugt || i.op == Op::uge || i.op == Op::sgt || i.op == Op::sge;
            const bool inclusive = i.op == Op::ule || i.op == Op::uge || i.op == Op::sle || i.op == Op::sge;
            out.push_back(inclusive ? -b.less(greater ? x : y, greater ? y : x)
                                    : b.less(greater ? y : x, greater ? x : y));
            break;
        }
        case Op::lnot: out = {-a[0][0]}; break;
        case Op::land: case Op::lor: case Op::lxor: case Op::implies: {
            auto v = i.op == Op::implies ? a.back()[0] : a[0][0];
            if (i.op == Op::implies) {
                for (std::size_t j = a.size()-1; j-- > 0;) v = b.lor(-a[j][0], v);
            } else for (std::size_t j = 1; j < a.size(); ++j)
                v = i.op == Op::land ? b.land(v, a[j][0]) : i.op == Op::lor ? b.lor(v, a[j][0]) : b.lxor(v, a[j][0]);
            out = {v}; break;
        }
        case Op::eq: case Op::ne: {
            auto v = 1;
            for (std::size_t j = 1; j < a.size() && v != -1 && b.ok(); ++j) {
                if (i.op == Op::eq) v = b.land(v, b.equal(a[0], a[j]));
                else for (std::size_t k = 0; k < j && v != -1 && b.ok(); ++k)
                    v = b.land(v, -b.equal(a[k], a[j]));
            }
            out = {v}; break;
        }
        case Op::ite: out = b.choose(a[0][0], a[1], a[2]); break;
        default: return false;
        }
        if (!b.ok()) return false;
        stack.push_back(std::move(out));
    }
    if (stack.size() != 1 || stack.back().size() != 1 || !b.ok()) return false;
    b.root(stack.back()[0]);
    return b.ok();
}
} // namespace detail

inline bool builtin(std::string_view name) {
    if (is_bool_builtin(name) || detail::lookup(name)) return true;
    // These QF_BV symbols also belong to the initial signature. Some are
    // expanded by Session and others have no executable implementation.
    for (auto op : {"bvnand", "bvnor", "bvxnor"})
        if (name == op) return true;
    return false;
}

struct WideResult { CheckResult status; WideModel model; std::string reason; };
inline unsigned width_wide(const SExpr& term, const Environment& env) {
    detail::Program p;
    return detail::compile(term, env, p, 0, nullptr, nullptr, wide_max_width);
}
inline Integer value_wide(const SExpr& term, const Environment& env, const WideModel& model) {
    detail::Program p;
    detail::compile(term, env, p, 0, nullptr, nullptr, wide_max_width);
    sat_detail::WorkBudget work{static_cast<std::size_t>(-1)};
    detail::WideValue value;
    if (!detail::evaluate_wide(term, env, model, value, work)) throw std::logic_error("BV evaluation limit");
    return value.value;
}
inline std::string literal_wide(unsigned width, const Integer& n) {
    if (width > wide_max_width) throw std::invalid_argument("BV width exceeds 128 bits");
    if (n.negative() || n.bit_length() > (width ? width : 1))
        throw std::invalid_argument("out-of-sort BV literal");
    if (!width) return n.is_zero() ? "false" : "true";
    std::string text = "#b";
    for (unsigned i = width; i; --i) text += n.test_bit(i - 1) ? '1' : '0';
    return text;
}
namespace detail {
inline SatLimits bv_sat_limits(std::size_t max_work) {
    SatLimits limits;
    limits.max_work = max_work;
    return limits;
}

// Returns null only when the projected model satisfies every source assertion.
inline const char* replay_wide(const BitBlast& bb, const std::vector<signed char>& values,
                               const Environment& env, const std::vector<SExpr>& assertions,
                               WideModel& model, sat_detail::WorkBudget& work, unsigned cap) {
    for (const auto& entry : bb.inputs()) {
        if (!work.spend()) return "BV work limit";
        const auto id = BitBlast::index(entry.second);
        if (id >= values.size() || !values[id]) return "invalid BV witness";
        if (values[id] > 0) model.at(entry.first.first) += Integer(1) << entry.first.second;
    }
    for (const auto& term : assertions) {
        WideValue checked;
        if (!evaluate_wide(term, env, model, checked, work, nullptr, cap)) return "BV work limit";
        if (checked.width || checked.value != Integer(1)) return "invalid BV witness";
    }
    return nullptr;
}

// Generalized wide check backing the arbitrary-width API. `cap` is the largest
// permitted width of any single bit-vector: a width above it raises an
// `unsupported` Error, while exhausted size/work budgets (or the bounded Boolean
// backend) return `unknown`. SAT models are validated against the source.
inline WideResult check_wide_impl(const Environment& env,
                                  const std::vector<SExpr>& assertions,
                                  unsigned cap,
                                  std::size_t max_bits, std::size_t max_work,
                                  SatLimits limits, WorkStatistics* stats = nullptr) {
    const auto exhausted = [] { return WideResult{CheckResult::unknown, {}, "BV work limit"}; };
    sat_detail::WorkBudget work{max_work};
    BitBlast bb(work, limits);
    struct Measure {
        WorkStatistics* stats;
        const BitBlast& bb;
        const sat_detail::WorkBudget& work;
        std::size_t initial_work;
        ~Measure() {
            if (stats) *stats = {initial_work - work.remaining, bb.gates(), bb.variables(), bb.literals()};
        }
    } measure{stats, bb, work, max_work};
    WideModel model;
    for (const auto& entry : env) {
        if (!work.spend()) return exhausted();
        if (entry.second > cap)
            throw Error({}, "BV width exceeds " + std::to_string(cap) + " bits", ErrorCategory::unsupported);
        if (builtin(entry.first)) throw Error({}, "invalid BV declaration", ErrorCategory::semantic);
        model.emplace(entry.first, Integer{});
    }
    std::vector<Program> programs;
    std::map<std::string, unsigned> referenced;
    for (const auto& term : assertions) {
        auto& p = programs.emplace_back();
        unsigned root;
        try { root = compile(term, env, p, 0, &work, nullptr, cap, true, limits.max_depth); }
        catch (const Error& e) {
            if (e.category() != ErrorCategory::resource_limit) throw;
            return {CheckResult::unknown, {}, e.what()};
        }
        if (root) throw Error(term.span, "assertion must have Bool sort", ErrorCategory::semantic);
        for (const auto& i : p) if (i.op == Op::variable) referenced.emplace(i.name, i.width);
    }
    std::size_t bits = 0;
    for (const auto& entry : referenced) {
        const auto count = entry.second ? entry.second : 1;
        if (count > max_bits - bits) return {CheckResult::unknown, {}, "BV search bit limit"};
        bits += count;
    }
    for (const auto& p : programs) if (!blast(p, bb)) return {CheckResult::unknown, {}, bb.reason()};
    std::vector<signed char> values;
    const auto status = bb.solve(values);
    if (status == CheckResult::unknown) return exhausted();
    if (status == CheckResult::unsat) return {CheckResult::unsat, {}, {}};
    if (const auto* reason = replay_wide(bb, values, env, assertions, model, work, cap))
        return {CheckResult::unknown, {}, reason};
    return {CheckResult::sat, std::move(model), {}};
}
} // namespace detail

// Additive arbitrary-width extended API. Widths up to limits.max_width are
// handled by multi-word bit-blasting; a width above the configured size limit
// is an `unsupported` Error (never a truncated value) and exhausted size/work
// budgets return `unknown` (never a fabricated sat/unsat). Everything above is
// strictly additive: the legacy width_wide/value_wide/literal_wide/check_wide
// overloads keep their fixed 128-bit cap, and all pre-existing names are stable.
inline unsigned width_arbitrary(const SExpr& term, const Environment& env,
                                const WideLimits& limits = wide_default_limits) {
    const unsigned cap = detail::wide_cap(limits.max_width);
    detail::Program p;
    // Let-bound references need only the binding's sort here. Expanding a
    // shared term to a full tape is solver work and may exceed the tape limit.
    sat_detail::WorkBudget work{limits.max_work};
    return detail::compile(term, env, p, 0, &work, nullptr, cap, false);
}
inline Integer value_arbitrary(const SExpr& term, const Environment& env, const WideModel& model,
                               const WideLimits& limits = wide_default_limits) {
    const unsigned cap = detail::wide_cap(limits.max_width);
    width_arbitrary(term, env, limits);
    sat_detail::WorkBudget work{static_cast<std::size_t>(-1)};
    detail::WideValue value;
    if (!detail::evaluate_wide(term, env, model, value, work, nullptr, cap))
        throw std::logic_error("BV evaluation limit");
    return value.value;
}
inline std::string literal_arbitrary(unsigned width, const Integer& n,
                                     const WideLimits& limits = wide_default_limits) {
    const unsigned cap = detail::wide_cap(limits.max_width);
    if (width > cap)
        throw Error({}, "BV width exceeds " + std::to_string(cap) + " bits", ErrorCategory::unsupported);
    if (n.negative() || n.bit_length() > (width ? width : 1))
        throw std::invalid_argument("out-of-sort BV literal");
    if (!width) return n.is_zero() ? "false" : "true";
    std::string text = "#b";
    for (unsigned i = width; i; --i) text += n.test_bit(i - 1) ? '1' : '0';
    return text;
}
inline WideResult check_arbitrary(const Environment& env, const std::vector<SExpr>& assertions,
                                  const WideLimits& limits, SatLimits sat_limits,
                                  WorkStatistics* stats = nullptr) {
    return detail::check_wide_impl(env, assertions, detail::wide_cap(limits.max_width),
                                   limits.max_bits, limits.max_work, sat_limits, stats);
}

inline WideResult check_arbitrary(const Environment& env, const std::vector<SExpr>& assertions,
                                  const WideLimits& limits = wide_default_limits) {
    return check_arbitrary(env, assertions, limits, detail::bv_sat_limits(limits.max_work));
}

inline WideResult check_wide(const Environment& env, const std::vector<SExpr>& assertions,
                             std::size_t max_bits, std::size_t max_work, SatLimits limits) {
    return check_arbitrary(env, assertions, {wide_max_width, max_bits, max_work}, limits);
}

inline WideResult check_wide(const Environment& env, const std::vector<SExpr>& assertions,
                             std::size_t max_bits = 128, std::size_t max_work = 10000000) {
    return check_arbitrary(env, assertions, {wide_max_width, max_bits, max_work});
}
inline unsigned width(const SExpr& term, const Environment& env) {
    detail::Program p;
    return detail::compile(term, env, p);
}
inline std::uint64_t value(const SExpr& term, const Environment& env, const Model& model) {
    detail::Program p;
    detail::compile(term, env, p);
    std::vector<std::uint64_t> stack;
    return detail::run(p, model, stack);
}
inline std::string literal(unsigned width, std::uint64_t n) {
    if (n > detail::mask(width)) throw std::invalid_argument("out-of-sort BV literal");
    if (!width) return n ? "true" : "false";
    std::string text = "#b";
    for (unsigned i = width; i; --i) text += ((n >> (i - 1)) & 1) ? '1' : '0';
    return text;
}
// Separate proof search: a missing certificate is never evidence of UNSAT.
inline CertifiedBoolResult check_certified(const Environment& env,
                                            const std::vector<SExpr>& assertions,
                                            std::size_t max_bits,
                                            std::size_t max_work,
                                            std::size_t proof_work,
                                            unsigned width_cap, SatLimits limits) {
    width_cap = detail::wide_cap(width_cap);
    sat_detail::WorkBudget work{max_work};
    WideModel model;
    for (const auto& entry : env) {
        if (!work.spend()) return {};
        if (entry.second > width_cap || builtin(entry.first))
            throw Error({}, "invalid BV declaration", ErrorCategory::semantic);
        model.emplace(entry.first, Integer{});
    }
    std::vector<detail::Program> programs;
    std::map<std::string, unsigned> referenced;
    for (const auto& term : assertions) {
        auto& program = programs.emplace_back();
        unsigned root;
        try { root = detail::compile(term, env, program, 0, &work, nullptr, width_cap, true, limits.max_depth); }
        catch (const Error& e) {
            if (e.category() != ErrorCategory::resource_limit) throw;
            return {};
        }
        if (root) throw Error(term.span, "assertion must have Bool sort", ErrorCategory::semantic);
        for (const auto& instruction : program)
            if (instruction.op == detail::Op::variable)
                referenced.emplace(instruction.name, instruction.width);
    }
    std::size_t bits = 0;
    for (const auto& entry : referenced) {
        const auto count = entry.second ? entry.second : 1;
        if (count > max_bits - bits) return {};
        bits += count;
    }
    detail::BitBlast blast(work, limits);
    for (const auto& program : programs)
        if (!detail::blast(program, blast)) return {};
    std::vector<signed char> values;
    auto out = blast.certify(proof_work, values);
    if (out.result.status != CheckResult::sat) return out;
    if (detail::replay_wide(blast, values, env, assertions, model, work, width_cap)) return {};
    // Preserve the certified API's Boolean model representation on SAT.
    for (std::size_t id = 1; id < values.size(); ++id) {
        const auto bit = static_cast<int>(id + 1);
        if (!blast.named(bit)) continue;
        if (!work.spend()) return {};
        out.result.model.emplace(detail::BitBlast::name(bit), values[id] > 0);
    }
    return out;
}

inline CertifiedBoolResult check_certified(const Environment& env,
                                            const std::vector<SExpr>& assertions,
                                            std::size_t max_bits = 16,
                                            std::size_t max_work = 10000000,
                                            std::size_t proof_work = 10000000,
                                            unsigned width_cap = 64) {
    return check_certified(env, assertions, max_bits, max_work, proof_work, width_cap,
                           detail::bv_sat_limits(max_work));
}

inline Result check(const Environment& env, const std::vector<SExpr>& assertions,
                    std::size_t max_bits, std::size_t max_work, SatLimits limits) {
    const auto exhausted = [] { return Result{CheckResult::unknown, {}, "BV work limit"}; };
    sat_detail::WorkBudget work{max_work};
    Model model;
    for (const auto& entry : env) {
        if (!work.spend()) return exhausted();
        if (entry.second > 64 || builtin(entry.first)) throw Error({}, "invalid BV declaration");
        model.emplace(entry.first, 0);
    }
    std::vector<detail::Program> programs;
    std::map<std::string, unsigned> referenced;
    for (const auto& term : assertions) {
        auto& p = programs.emplace_back();
        unsigned root = 0;
        try {
            root = detail::compile(term, env, p, 0, &work, nullptr, 64, true, limits.max_depth);
        } catch (const Error& e) {
            if (e.category() != ErrorCategory::resource_limit) throw;
            return {CheckResult::unknown, {}, e.what()};
        }
        if (root) throw Error(term.span, "assertion must have Bool sort");
        for (const auto& i : p)
            if (i.op == detail::Op::variable) referenced.emplace(i.name, i.width);
    }
    std::size_t bits = 0;
    for (const auto& v : referenced) {
        const auto count = v.second ? v.second : 1;
        if (count > max_bits - bits)
            return {CheckResult::unknown, {}, "BV search bit limit"};
        bits += count;
    }
    if (bits > 16) {
        detail::BitBlast blast(work, limits);
        for (const auto& p : programs)
            if (!detail::blast(p, blast)) return {CheckResult::unknown, {}, blast.reason()};
        std::vector<signed char> values;
        const auto status = blast.solve(values);
        if (status == CheckResult::unknown) return exhausted();
        if (status == CheckResult::unsat) return {CheckResult::unsat, {}, {}};
        for (const auto& entry : blast.inputs()) {
            if (!work.spend()) return exhausted();
            const auto id = detail::BitBlast::index(entry.second);
            if (id >= values.size() || !values[id]) return {CheckResult::unknown, {}, "invalid BV witness"};
            if (values[id] > 0) model.at(entry.first.first) |= std::uint64_t{1} << entry.first.second;
        }
        for (const auto& term : assertions) {
            detail::TypedValue checked;
            if (!detail::evaluate_source(term, env, model, checked, work)) return exhausted();
            if (checked.width != 0 || checked.value != 1)
                return {CheckResult::unknown, {}, "invalid BV witness"};
        }
        return {CheckResult::sat, std::move(model), {}};
    }
    std::vector<std::uint64_t> stack;
    for (std::uint64_t row = 0; row < (std::uint64_t{1} << bits); ++row) {
        if (!work.spend(referenced.size())) return exhausted();
        auto rest = row;
        for (const auto& v : referenced) {
            model.at(v.first) = rest & detail::mask(v.second);
            rest >>= v.second ? v.second : 1;
        }
        bool matches = true;
        for (const auto& p : programs) {
            if (!work.spend(p.size())) return exhausted();
            if (!detail::run(p, model, stack)) { matches = false; break; }
        }
        if (matches) {
            for (const auto& term : assertions) {
                detail::TypedValue checked;
                if (!detail::evaluate_source(term, env, model, checked, work)) return exhausted();
                if (checked.width != 0 || checked.value != 1)
                    return {CheckResult::unknown, {}, "invalid BV witness"};
            }
            return {CheckResult::sat, std::move(model), {}};
        }
    }
    return {CheckResult::unsat, {}, {}};
}
inline Result check(const Environment& env, const std::vector<SExpr>& assertions,
                    std::size_t max_bits = 16, std::size_t max_work = 10000000) {
    return check(env, assertions, max_bits, max_work, detail::bv_sat_limits(max_work));
}
} // namespace smtlib2::bv_solver
