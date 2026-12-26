#pragma once
#include "Symbol.hpp"
#include "../libbignum/BigInt.hpp"

namespace Firestone::proof {
using Integer = firestone::bignum::BigInt;
enum class Op {
    Free, Bound, Constant, True, False, Number, Lambda, Apply, Imp, And, Or, Not,
    Equal, Forall, Exists, Add, Sub, Mul, Neg, Le, Lt, Succ,
    BvAnd, BvOr, BvXor, BvNot, BvShl, BvLShr, BvUlt, BvUle
};
inline bool numeric(Sort s) { return s == Sort::Int || s == Sort::Nat || s == Sort::BitVector; }
class Term {
    struct Node;
    std::shared_ptr<const Node> n_;
    explicit Term(std::shared_ptr<const Node> node) : n_(std::move(node)) {}
    static Term make(Op, Type, std::string, std::size_t, std::optional<Type>, std::vector<Term>);
    // Nonzero free-variable indices are reserved for elaborator locals.
    static Term local(std::string name, Type t, std::size_t identity) {
        require(identity != 0, "invalid local identity");
        check_name(name); return make(Op::Free, std::move(t), std::move(name), identity, {}, {});
    }
    friend class Elaborator;
public:
    Term() = delete;
    Term(const Term&) = default;
    Term& operator=(const Term&) = default;
    static Term free(std::string name, Type t) {
        check_name(name); return make(Op::Free, std::move(t), std::move(name), 0, {}, {});
    }
    static Term bound(std::size_t index, Type t) {
        bounded(index <= structural_depth, "bound index limit");
        return make(Op::Bound, std::move(t), {}, index, {}, {});
    }
    static Term constant(std::string name, Type t) {
        check_name(name); return make(Op::Constant, std::move(t), std::move(name), 0, {}, {});
    }
    static Term truth(bool value) { return make(value ? Op::True : Op::False, Type::boolean(), {}, 0, {}, {}); }
    static Term number(Integer value, Type t = Type::integer()) {
        require(numeric(t.kind()), "not a numeric sort");
        bounded(value.bit_length() <= 4096, "integer literal limit");
        if (t.kind() != Sort::Int) require(value.sign() >= 0, "negative unsigned/natural literal");
        if (t.kind() == Sort::BitVector) require(value.bit_length() <= t.width(), "bitvector literal out of range");
        return make(Op::Number, std::move(t), value.to_string(), 0, {}, {});
    }
    static Term bind(Op op, Type domain, Term body) {
        require(op == Op::Lambda || op == Op::Forall || op == Op::Exists, "not a binder");
        Type result = op == Op::Lambda ? Type::arrow(domain, body.type()) : Type::boolean();
        if (op != Op::Lambda) require(body.type() == Type::boolean(), "quantifier body must be boolean");
        return make(op, std::move(result), {}, 0, std::move(domain), {std::move(body)});
    }
    static Term apply(Op op, std::vector<Term> args);
    Op op() const;
    const Type& type() const;
    const std::string& symbol() const;
    std::size_t index() const;
    const Type& binder_type() const;
    const std::vector<Term>& args() const;
    const std::string& key() const;
    std::size_t depth() const;
    bool contains_local() const;
    friend bool operator==(const Term& a, const Term& b) { return a.key() == b.key(); }
    friend bool operator!=(const Term& a, const Term& b) { return !(a == b); }
    friend bool operator<(const Term& a, const Term& b) { return a.key() < b.key(); }
};
struct Term::Node {
    Op op; Type type; std::string symbol; std::size_t index; std::optional<Type> binder;
    std::vector<Term> args; std::string key; std::size_t depth; bool contains_local;
};
inline Term Term::make(Op op, Type type, std::string name, std::size_t index,
                       std::optional<Type> binder, std::vector<Term> args) {
    std::string key = std::to_string(static_cast<unsigned>(op)) + ";";
    field(key, type.key()); field(key, name); field(key, std::to_string(index));
    field(key, binder ? binder->key() : "");
    std::size_t depth = 1;
    bool contains_local = op == Op::Free && index != 0;
    for (const auto& a : args) {
        depth = std::max(depth, a.depth() + 1);
        contains_local = contains_local || a.contains_local();
        bounded(key.size() + a.key().size() <= structural_limit, "term size limit");
        field(key, a.key());
    }
    bounded(depth <= structural_depth && key.size() <= structural_limit, "term structural limit");
    return Term(std::make_shared<Node>(Node{op, std::move(type), std::move(name), index,
                                           std::move(binder), std::move(args), std::move(key), depth, contains_local}));
}
inline Op Term::op() const { return n_->op; }
inline const Type& Term::type() const { return n_->type; }
inline const std::string& Term::symbol() const { return n_->symbol; }
inline std::size_t Term::index() const { return n_->index; }
inline const Type& Term::binder_type() const { require(bool(n_->binder), "not a binder"); return *n_->binder; }
inline const std::vector<Term>& Term::args() const { return n_->args; }
inline const std::string& Term::key() const { return n_->key; }
inline std::size_t Term::depth() const { return n_->depth; }
inline bool Term::contains_local() const { return n_->contains_local; }
inline bool is_binder(Op op) { return op == Op::Lambda || op == Op::Forall || op == Op::Exists; }
inline Term Term::apply(Op op, std::vector<Term> a) {
    const auto arity = [&](std::size_t n) { require(a.size() == n, "incorrect term arity"); };
    auto result = Type::boolean();
    switch (op) {
    case Op::Apply:
        arity(2);
        require(a[0].type().kind() == Sort::Arrow && a[0].type().children()[0] == a[1].type(), "application type mismatch");
        result = a[0].type().children()[1]; break;
    case Op::Not: arity(1); require(a[0].type() == result, "boolean operand expected"); break;
    case Op::And: case Op::Or: case Op::Imp:
        arity(2); require(a[0].type() == result && a[1].type() == result, "boolean operands expected"); break;
    case Op::Equal: arity(2); require(a[0].type() == a[1].type(), "equality type mismatch"); break;
    case Op::Neg:
        arity(1); require(a[0].type().kind() == Sort::Int || a[0].type().kind() == Sort::BitVector, "invalid negation");
        result = a[0].type(); break;
    case Op::Succ:
        arity(1); require(a[0].type().kind() == Sort::Nat, "natural expected"); result = a[0].type(); break;
    case Op::Add: case Op::Sub: case Op::Mul:
        arity(2);
        require(a[0].type() == a[1].type() && numeric(a[0].type().kind()), "numeric operands mismatch");
        require(op != Op::Sub || a[0].type().kind() != Sort::Nat, "natural subtraction unsupported");
        result = a[0].type(); break;
    case Op::Le: case Op::Lt:
        arity(2); require(a[0].type() == a[1].type() && (a[0].type().kind() == Sort::Int || a[0].type().kind() == Sort::Nat), "integer comparison expected"); break;
    case Op::BvNot:
        arity(1); require(a[0].type().kind() == Sort::BitVector, "bitvector expected"); result = a[0].type(); break;
    case Op::BvAnd: case Op::BvOr: case Op::BvXor: case Op::BvShl: case Op::BvLShr: case Op::BvUlt: case Op::BvUle:
        arity(2); require(a[0].type() == a[1].type() && a[0].type().kind() == Sort::BitVector, "bitvector operands mismatch");
        if (op != Op::BvUlt && op != Op::BvUle) result = a[0].type();
        break;
    default: throw Error("non-application operator");
    }
    return make(op, std::move(result), {}, 0, {}, std::move(a));
}
inline Term unary(Op op, Term a) { return Term::apply(op, {std::move(a)}); }
inline Term binary(Op op, Term a, Term b) { return Term::apply(op, {std::move(a), std::move(b)}); }
inline Term implies(Term a, Term b) { return binary(Op::Imp, std::move(a), std::move(b)); }
inline Term equal(Term a, Term b) { return binary(Op::Equal, std::move(a), std::move(b)); }
inline Term conjunction(Term a, Term b) { return binary(Op::And, std::move(a), std::move(b)); }
inline Term disjunction(Term a, Term b) { return binary(Op::Or, std::move(a), std::move(b)); }
inline Term negate(Term a) { return unary(Op::Not, std::move(a)); }
inline Term rebuild(const Term& t, std::vector<Term> children) {
    if (is_binder(t.op())) { require(children.size() == 1, "binder arity"); return Term::bind(t.op(), t.binder_type(), children[0]); }
    if (t.args().empty()) { require(children.empty(), "leaf arity"); return t; }
    return Term::apply(t.op(), std::move(children));
}
}
