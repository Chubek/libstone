#ifndef FIRESTONE_LIBSYNTH_COMMON_HPP
#define FIRESTONE_LIBSYNTH_COMMON_HPP

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace libstone::firestone::synth {

enum class Sort { Int, Bool };
using Value = std::variant<std::int64_t, bool>;
using Inputs = std::vector<Value>;
using Signature = std::vector<Sort>;
enum class Op { Constant, Input, Add, Sub, Mul, Eq, Lt, Le, Not, And, Or, Ite };

inline bool valid_sort(Sort s) { return s == Sort::Int || s == Sort::Bool; }
inline Sort sort_of(const Value& v) {
    return std::holds_alternative<bool>(v) ? Sort::Bool : Sort::Int;
}
inline bool conforms(std::span<const Value> v, std::span<const Sort> sig) {
    if (v.size() != sig.size()) return false;
    for (std::size_t i = 0; i < v.size(); ++i)
        if (sort_of(v[i]) != sig[i]) return false;
    return true;
}
inline std::string_view spelling(Op op) {
    switch (op) {
    case Op::Constant: return "const";
    case Op::Input: return "input";
    case Op::Add: return "+";
    case Op::Sub: return "-";
    case Op::Mul: return "*";
    case Op::Eq: return "=";
    case Op::Lt: return "<";
    case Op::Le: return "<=";
    case Op::Not: return "not";
    case Op::And: return "and";
    case Op::Or: return "or";
    case Op::Ite: return "ite";
    }
    throw std::invalid_argument("invalid LibSynth operator");
}
inline std::optional<Sort> result_sort(Op op, std::span<const Sort> args) {
    if (!std::all_of(args.begin(), args.end(), valid_sort)) return std::nullopt;
    switch (op) {
    case Op::Add: case Op::Sub: case Op::Mul:
        if (args.size() == 2 && args[0] == Sort::Int && args[1] == Sort::Int) return Sort::Int;
        break;
    case Op::Lt: case Op::Le:
        if (args.size() == 2 && args[0] == Sort::Int && args[1] == Sort::Int) return Sort::Bool;
        break;
    case Op::Eq:
        if (args.size() == 2 && args[0] == args[1]) return Sort::Bool;
        break;
    case Op::Not:
        if (args.size() == 1 && args[0] == Sort::Bool) return Sort::Bool;
        break;
    case Op::And: case Op::Or:
        if (args.size() == 2 && args[0] == Sort::Bool && args[1] == Sort::Bool) return Sort::Bool;
        break;
    case Op::Ite:
        if (args.size() == 3 && args[0] == Sort::Bool && args[1] == args[2]) return args[1];
        break;
    default: break;
    }
    return std::nullopt;
}

class Expr;
using Term = std::shared_ptr<const Expr>;
class Expr final {
    Op op_;
    Sort sort_;
    Value value_;
    std::size_t index_;
    std::vector<Term> args_;
    std::size_t size_, depth_;
    std::uint64_t structural_key_;

    static std::uint64_t mix(std::uint64_t h, std::uint64_t v) noexcept {
        h ^= v + UINT64_C(0x9e3779b97f4a7c15) + (h << 6) + (h >> 2);
        return (h ^ (h >> 27)) * UINT64_C(0x94d049bb133111eb);
    }
    std::uint64_t compute_key() const noexcept {
        auto h = mix(static_cast<std::uint64_t>(op_), static_cast<std::uint64_t>(sort_));
        if (op_ == Op::Constant)
            return mix(h, sort_ == Sort::Int ? static_cast<std::uint64_t>(std::get<std::int64_t>(value_))
                                              : static_cast<std::uint64_t>(std::get<bool>(value_)));
        if (op_ == Op::Input) return mix(h, index_);
        for (const auto& a : args_) h = mix(h, a->structural_key());
        return h;
    }
    Expr(Op op, Sort sort, Value val, std::size_t idx, std::vector<Term> args,
         std::size_t size, std::size_t depth)
        : op_(op), sort_(sort), value_(val), index_(idx), args_(std::move(args)),
          size_(size), depth_(depth), structural_key_(compute_key()) {}
public:
    // Rvalue construction copies so both expressions keep their typed operands.
    Expr(const Expr&) = default;
    Expr& operator=(const Expr&) = delete;
    static constexpr std::size_t max_arity = 3;
    static constexpr std::size_t max_nodes = 65535;
    static constexpr std::size_t max_depth = 128;
    static Term literal(Value val) {
        return Term(new Expr(Op::Constant, sort_of(val), val, 0, {}, 1, 1));
    }
    static Term input(std::size_t i, Sort s) {
        if (!valid_sort(s)) throw std::invalid_argument("invalid input sort");
        return Term(new Expr(Op::Input, s, false, i, {}, 1, 1));
    }
    static Term apply(Op op, std::vector<Term> args) {
        std::vector<Sort> sorts;
        std::size_t size = 1, depth = 1;
        if (args.size() > max_arity) throw std::invalid_argument("too many operands");
        for (const auto& a : args) {
            if (!a) throw std::invalid_argument("null operand");
            sorts.push_back(a->sort());
            size += a->size();
            depth = std::max(depth, a->depth() + 1);
        }
        auto s = result_sort(op, sorts);
        if (!s) throw std::invalid_argument("invalid operator application");
        if (size > max_nodes || depth > max_depth) throw std::length_error("term too large");
        return Term(new Expr(op, *s, false, 0, std::move(args), size, depth));
    }
    Op op() const noexcept { return op_; }
    Sort sort() const noexcept { return sort_; }
    const Value& value() const noexcept { return value_; }
    std::size_t input_index() const noexcept { return index_; }
    const std::vector<Term>& args() const noexcept { return args_; }
    std::size_t size() const noexcept { return size_; }
    std::size_t depth() const noexcept { return depth_; }
    // A structural fingerprint, not a proof of equality or a persistent ID.
    std::uint64_t structural_key() const noexcept { return structural_key_; }
};

struct TermHash {
    std::size_t operator()(const Term& term) const noexcept {
        return term ? static_cast<std::size_t>(term->structural_key()) : 0;
    }
};
struct TermEqual {
    bool operator()(const Term& a, const Term& b) const noexcept {
        if (a == b) return true;
        if (!a || !b || a->structural_key() != b->structural_key() ||
            a->op() != b->op() || a->sort() != b->sort() || a->size() != b->size() ||
            a->args().size() != b->args().size()) return false;
        if (a->op() == Op::Constant) return a->value() == b->value();
        if (a->op() == Op::Input) return a->input_index() == b->input_index();
        for (std::size_t i = 0; i < a->args().size(); ++i)
            if (!(*this)(a->args()[i], b->args()[i])) return false;
        return true;
    }
};

inline bool well_typed(const Term& t, std::span<const Sort> sig) {
    if (!t) return false;
    if (t->op() == Op::Input)
        return t->input_index() < sig.size() && sig[t->input_index()] == t->sort();
    return std::all_of(t->args().begin(), t->args().end(),
                       [&](const Term& a) { return well_typed(a, sig); });
}
inline std::string value_text(Value v) {
    if (const auto* b = std::get_if<bool>(&v)) return *b ? "true" : "false";
    return std::to_string(std::get<std::int64_t>(v));
}
inline std::string term_text(const Term& t) {
    if (!t) throw std::invalid_argument("null term");
    if (t->op() == Op::Constant) return value_text(t->value());
    if (t->op() == Op::Input)
        return std::string(t->sort() == Sort::Int ? "i" : "b") + std::to_string(t->input_index());
    std::string out = "(";
    out += spelling(t->op());
    for (const auto& arg : t->args()) { out += ' '; out += term_text(arg); }
    return out + ')';
}
namespace detail {
inline std::optional<std::int64_t> arithmetic(Op op, std::int64_t a, std::int64_t b) {
    constexpr auto lo = std::numeric_limits<std::int64_t>::min();
    constexpr auto hi = std::numeric_limits<std::int64_t>::max();
    if (op == Op::Add) {
        if ((b > 0 && a > hi - b) || (b < 0 && a < lo - b)) return std::nullopt;
        return a + b;
    }
    if (op == Op::Sub) {
        if ((b > 0 && a < lo + b) || (b < 0 && a > hi + b)) return std::nullopt;
        return a - b;
    }
    if ((a > 0 && b > 0 && a > hi / b) ||
        (a > 0 && b < 0 && b < lo / a) ||
        (a < 0 && b > 0 && a < lo / b) ||
        (a < 0 && b < 0 && a < hi / b)) return std::nullopt;
    return a * b;
}
} // namespace detail

// nullopt means an evaluated input is missing/ill-typed or arithmetic overflowed.
inline std::optional<Value> evaluate(const Term& t, std::span<const Value> in) {
    if (!t) return std::nullopt;
    const auto op = t->op();
    if (op == Op::Constant) return t->value();
    if (op == Op::Input) {
        const auto i = t->input_index();
        if (i >= in.size() || sort_of(in[i]) != t->sort()) return std::nullopt;
        return in[i];
    }
    const auto& args = t->args();
    const auto a = evaluate(args[0], in);
    if (!a) return std::nullopt;
    if (op == Op::Not) return Value{!std::get<bool>(*a)};
    if (op == Op::And && !std::get<bool>(*a)) return Value{false};
    if (op == Op::Or && std::get<bool>(*a)) return Value{true};
    if (op == Op::Ite) return evaluate(args[std::get<bool>(*a) ? 1 : 2], in);
    const auto b = evaluate(args[1], in);
    if (!b) return std::nullopt;
    if (op == Op::And || op == Op::Or) return b;
    if (op == Op::Eq) return Value{*a == *b};
    const auto x = std::get<std::int64_t>(*a), y = std::get<std::int64_t>(*b);
    if (op == Op::Lt) return Value{x < y};
    if (op == Op::Le) return Value{x <= y};
    if (auto z = detail::arithmetic(op, x, y)) return Value{*z};
    return std::nullopt;
}

struct Example { Inputs inputs; Value output; };
inline bool agrees(const Term& t, const Example& e) {
    const auto v = evaluate(t, e.inputs);
    return v && *v == e.output;
}
enum class SearchStatus { Found, Exhausted, Limit, Unknown };
struct SearchResult {
    SearchStatus status = SearchStatus::Exhausted;
    Term term;
    std::size_t work = 0;
    std::size_t solver_calls = 0; // Actual SMT calls in symbolic synthesis.
};

} // namespace libstone::firestone::synth
#endif
