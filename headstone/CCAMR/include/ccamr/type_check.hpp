#pragma once
/// @file type_check.hpp
/// @implstring Opt-in, bounded checking of Lua annotation contracts. Unresolved
/// values flow through the gradual type Any. Subtyping is a separate structural
/// relation over names, joins, meets and contravariant/covariant arrows.
#include "ast.hpp"
#include <algorithm>
#include <cstddef>
#include <deque>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ccamr::typing {

/// A malformed type term or a static type mismatch in a Lua chunk.
class CheckError : public Error {
public:
    CheckError(Span where, std::string message)
        : Error(where, "type check: " + std::move(message), ErrorCategory::syntax) {}
};

namespace detail {

using Kind = TypeTerm::Kind;
using Type = const TypeTerm*;

inline const TypeTerm any{Kind::name, "Any", {}, {}};
inline const TypeTerm never{Kind::name, "Never", {}, {}};
inline const TypeTerm nil{Kind::name, "Nil", {}, {}};
inline const TypeTerm boolean{Kind::name, "Boolean", {}, {}};
inline const TypeTerm integer{Kind::name, "Int64", {}, {}};
inline const TypeTerm floating{Kind::name, "Float64", {}, {}};
inline const TypeTerm number{Kind::name, "Number", {}, {}};
inline const TypeTerm string{Kind::name, "String", {}, {}};
inline const TypeTerm table{Kind::name, "Table", {}, {}};
inline const TypeTerm function{Kind::name, "Function", {}, {}};

inline bool named(Type type, std::string_view name) {
    return type->kind == Kind::name && type->name == name;
}

inline bool function_name(Type type) {
    return named(type, "Function") || named(type, "Closure") || named(type, "Callable");
}

[[noreturn]] inline void fail(Span where, std::string message) {
    throw CheckError(where, std::move(message));
}

class Work {
public:
    explicit Work(Limits limits)
        : remaining_(std::min(limits.tokens, std::numeric_limits<std::size_t>::max() / 8) * 8),
          nesting_(std::min<std::size_t>(limits.nesting, 256)) {}

    void spend(Span where, std::size_t amount = 1) {
        if (amount > remaining_) limit(where, "typing work limit exceeded");
        remaining_ -= amount;
    }

    void descend(Span where, std::size_t depth) const {
        if (depth > nesting_) limit(where, "typing nesting limit exceeded");
    }

    void validate(Type type, std::size_t depth = 1) {
        descend(type->span, depth);
        spend(type->span, 1 + type->name.size() / 16);
        switch (type->kind) {
        case Kind::name:
            if (type->children.empty() && is_type_name(type->name)) return;
            break;
        case Kind::union_: case Kind::intersection: case Kind::arrow:
            if (type->name.empty() && type->children.size() == 2) {
                for (const auto& child : type->children) validate(&child, depth + 1);
                return;
            }
            break;
        }
        fail(type->span, "malformed type term");
    }

    [[noreturn]] static void limit(Span where, const char* message) {
        throw Error(where, message, ErrorCategory::limit);
    }

private:
    std::size_t remaining_;
    std::size_t nesting_;
};

// Prove that the conjunction on the left implies the disjunction on the right.
// Flatten nonbranching connectives in place, and explore branching connectives
// lazily so short circuits avoid materializing a distributive normal form.
class Relation {
public:
    Relation(Work& work, Span where, bool gradual)
        : work_(work), where_(where), gradual_(gradual) {}

    bool accepts(Type actual, Type expected) {
        if (actual == expected) return true;
        return entails({actual}, {expected}, 1);
    }

private:
    using Terms = std::vector<Type>;

    bool atom(Type lhs, Type rhs, std::size_t depth) {
        work_.spend(where_);
        if (lhs == rhs || named(lhs, "Never") || named(rhs, "Unknown") ||
            (gradual_ && (named(lhs, "Any") || named(rhs, "Any"))))
            return true;
        if (gradual_ && function_name(lhs) && rhs->kind == Kind::arrow) return true;
        if (lhs->kind == Kind::arrow) {
            if (rhs->kind != Kind::arrow) return function_name(rhs);
            return entails({&rhs->children[0]}, {&lhs->children[0]}, depth + 1) &&
                   entails({&lhs->children[1]}, {&rhs->children[1]}, depth + 1);
        }
        if (rhs->kind != Kind::name) return false;
        if (lhs->name.size() == rhs->name.size()) {
            work_.spend(where_, lhs->name.size() / 16);
            if (lhs->name == rhs->name) return true;
        }
        return (named(rhs, "Number") && (named(lhs, "Int64") || named(lhs, "Float64"))) ||
               (named(rhs, "Closure") && named(lhs, "Callable")) ||
               (named(rhs, "Function") && function_name(lhs));
    }

    // Distinct built-in runtime tags cannot hold simultaneously. Number
    // includes both numeric representations; arrows share the Function tag.
    static int tag(Type type) {
        if (named(type, "Int64")) return 1;
        if (named(type, "Float64")) return 2;
        if (named(type, "Number")) return 3;
        if (named(type, "Nil")) return 4;
        if (named(type, "Boolean")) return 8;
        if (named(type, "String")) return 16;
        if (named(type, "Table")) return 32;
        if (type->kind == Kind::arrow || function_name(type)) return 64;
        if (named(type, "Thread")) return 128;
        if (named(type, "Userdata")) return 256;
        return 511;
    }

    bool entails(Terms lhs, Terms rhs, std::size_t depth) {
        work_.descend(where_, depth);
        for (std::size_t index = 0; index < lhs.size();) {
            work_.spend(where_);
            const auto term = lhs[index];
            if (term->kind == Kind::intersection) {
                lhs[index] = &term->children[0];
                lhs.push_back(&term->children[1]);
            } else if (term->kind == Kind::union_ || named(term, "Number")) {
                work_.spend(where_, lhs.size() + rhs.size());
                auto other = lhs;
                lhs[index] = term->kind == Kind::union_ ? &term->children[0] : &integer;
                other[index] = term->kind == Kind::union_ ? &term->children[1] : &floating;
                return entails(std::move(lhs), rhs, depth + 1) &&
                       entails(std::move(other), std::move(rhs), depth + 1);
            } else {
                if (named(term, "Never")) return true;
                ++index;
            }
        }
        for (std::size_t index = 0; index < rhs.size();) {
            work_.spend(where_);
            const auto term = rhs[index];
            if (term->kind == Kind::union_) {
                rhs[index] = &term->children[0];
                rhs.push_back(&term->children[1]);
            } else if (term->kind == Kind::intersection) {
                work_.spend(where_, lhs.size() + rhs.size());
                auto other = rhs;
                rhs[index] = &term->children[0];
                other[index] = &term->children[1];
                return entails(lhs, std::move(rhs), depth + 1) &&
                       entails(std::move(lhs), std::move(other), depth + 1);
            } else {
                if (named(term, "Unknown")) return true;
                ++index;
            }
        }
        int tags = 511;
        for (auto term : lhs) tags &= tag(term);
        if (!tags) return true;
        for (auto actual : lhs)
            for (auto expected : rhs)
                if (atom(actual, expected, depth)) return true;
        return false;
    }

    Work& work_;
    Span where_;
    bool gradual_;
};

inline void describe(Type type, std::string& text) {
    if (text.size() >= 128) return;
    if (type->kind == Kind::name) {
        text.append(type->name, 0, 128 - text.size());
        return;
    }
    text += '(';
    describe(&type->children[0], text);
    if (text.size() >= 128) return;
    text += type->kind == Kind::union_ ? " | " : type->kind == Kind::intersection ? " & " : " -> ";
    describe(&type->children[1], text);
    if (text.size() < 128) text += ')';
}

struct Signature {
    std::vector<Type> params;
    Type result;
};

struct ValueType {
    Type type = &any;
    const Signature* signature = nullptr;
};

struct ResultList {
    struct Value { ValueType type; Span where; };
    std::vector<Value> values;
    bool expands = false;

    Value at(std::size_t index, Span fallback) const {
        if (index < values.size()) return values[index];
        if (expands) return {{&any}, values.back().where};
        return {{&nil}, fallback};
    }
};

class Checker {
public:
    explicit Checker(Limits limits) : work_(limits), limits_(limits) {}

    void check(const Chunk& chunk) {
        scopes_.emplace_back();
        block(chunk.body, nullptr, 1);
    }

private:
    using Scope = std::unordered_map<std::string_view, ValueType>;

    Type hint(const std::optional<TypeTerm>& term) {
        if (!term) return &any;
        work_.validate(&*term);
        return &*term;
    }

    bool fits(Type actual, Type expected, Span where) {
        return Relation(work_, where, true).accepts(actual, expected);
    }

    void require(Type actual, Type expected, Span where, std::string_view context) {
        if (fits(actual, expected, where)) return;
        std::string actual_text, expected_text;
        describe(actual, actual_text);
        describe(expected, expected_text);
        fail(where, std::string(context) + ": expected " + expected_text + ", got " + actual_text);
    }

    // Charge copies when creating inferred compound types; AST terms otherwise
    // stay borrowed. A deque keeps pointers stable until the check finishes.
    TypeTerm copy(Type type, Span where, std::size_t depth) {
        work_.descend(where, depth);
        work_.spend(where, 1 + type->name.size() / 16);
        TypeTerm result{type->kind, type->name, {}, type->span};
        for (const auto& child : type->children)
            result.children.push_back(copy(&child, where, depth + 1));
        return result;
    }

    Type combine(Kind kind, Type lhs, Type rhs, Span where) {
        if (lhs == rhs && kind != Kind::arrow) return lhs;
        TypeTerm term{kind, {}, {}, where};
        term.children.push_back(copy(lhs, where, 2));
        term.children.push_back(copy(rhs, where, 2));
        inferred_.push_back(std::move(term));
        return &inferred_.back();
    }

    void bind(std::string_view name, ValueType type, Span where) {
        auto& current = scopes_.back();
        if (!current.count(name) && current.size() >= limits_.locals)
            Work::limit(where, "typing local limit exceeded");
        current.insert_or_assign(name, type);
    }

    const ValueType* lookup(std::string_view name, Span where) {
        bool default_environment = true;
        for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
            work_.spend(where);
            const auto found = scope->find(name);
            if (found != scope->end()) return &found->second;
            if (scope->count("_ENV")) default_environment = false;
        }
        if (!default_environment) return nullptr;
        const auto global = globals_.find(name);
        return global == globals_.end() ? nullptr : &global->second;
    }

    ResultList list(const std::vector<ExprPtr>& expressions, std::size_t depth) {
        ResultList result;
        for (const auto& value : expressions)
            result.values.push_back({expression(*value, depth), value->span});
        if (!expressions.empty()) {
            const auto kind = expressions.back()->kind();
            result.expands = kind == ExprKind::call || kind == ExprKind::method_call ||
                             kind == ExprKind::vararg;
        }
        return result;
    }

    ValueType signature(const Function& fn) {
        Signature sig{{}, hint(fn.return_type_hint)};
        if (fn.method) sig.params.push_back(&any);
        bool annotated = fn.return_type_hint.has_value();
        for (const auto& param : fn.params) {
            annotated = annotated || param.type_hint.has_value();
            sig.params.push_back(hint(param.type_hint));
        }
        const auto type = sig.params.size() == 1
            ? combine(Kind::arrow, sig.params.front(), sig.result, fn.span) : &function;
        if (!annotated) return {type};
        signatures_.push_back(std::move(sig));
        return {type, &signatures_.back()};
    }

    void function_body(const Function& fn, ValueType type, std::size_t depth) {
        scopes_.emplace_back();
        if (fn.method) bind("self", {}, fn.params_span);
        for (std::size_t i = 0; i < fn.params.size(); ++i) {
            const auto& param = fn.params[i];
            bind(param.name, {type.signature ? type.signature->params[i + (fn.method ? 1 : 0)] : &any},
                 param.span);
        }
        const Type result = fn.return_type_hint ? &*fn.return_type_hint : nullptr;
        Flow flow{result};
        const auto completion = block(fn.body, &flow, depth);
        scopes_.pop_back();
        // Goto needs a control-flow graph to determine whether the end is
        // reachable. Explicit returns are still checked in such functions.
        if (result && completion.reaches_next && !flow.has_goto)
            require(&nil, result, {fn.body.span.end, fn.body.span.end}, "implicit return");
    }

    Type call_type(Type callee, const ResultList& args, Span where, std::size_t depth) {
        work_.descend(where, depth);
        work_.spend(where);
        if (callee->kind == Kind::arrow) {
            const auto arg = args.at(0, where);
            return fits(arg.type.type, &callee->children[0], arg.where) ? &callee->children[1] : nullptr;
        }
        if (callee->kind == Kind::union_ || callee->kind == Kind::intersection) {
            auto lhs = call_type(&callee->children[0], args, where, depth + 1);
            auto rhs = call_type(&callee->children[1], args, where, depth + 1);
            if (callee->kind == Kind::union_ && (!lhs || !rhs)) return nullptr;
            if (!lhs || !rhs) return lhs ? lhs : rhs;
            if (callee->kind == Kind::intersection && named(args.at(0, where).type.type, "Any"))
                return &any;
            return combine(callee->kind, lhs, rhs, where);
        }
        if (named(callee, "Never")) return &never;
        if (function_name(callee) || named(callee, "Table") || named(callee, "Userdata") ||
            named(callee, "Any")) return &any;
        return nullptr;
    }

    Type call(ValueType callee, const ResultList& args, Span where) {
        if (callee.signature) {
            for (std::size_t i = 0; i < callee.signature->params.size(); ++i) {
                const auto arg = args.at(i, where);
                set({callee.signature->params[i]}, arg.type, arg.where, "argument");
            }
            return callee.signature->result;
        }
        if (callee.type->kind == Kind::arrow) {
            const auto arg = args.at(0, where);
            set({&callee.type->children[0]}, arg.type, arg.where, "argument");
            return &callee.type->children[1];
        }
        const auto result = call_type(callee.type, args, where, 1);
        if (!result) fail(where, "no applicable call signature");
        return result;
    }

    Type without_nil(Type type, Span where, std::size_t depth) {
        work_.descend(where, depth);
        work_.spend(where);
        if (named(type, "Nil")) return &never;
        if (type->kind != Kind::union_ && type->kind != Kind::intersection) return type;
        const auto lhs = without_nil(&type->children[0], where, depth + 1);
        const auto rhs = without_nil(&type->children[1], where, depth + 1);
        if (type->kind == Kind::union_) {
            if (lhs == &never) return rhs;
            if (rhs == &never) return lhs;
        } else if (lhs == &never || rhs == &never) {
            return &never;
        }
        if (lhs == &type->children[0] && rhs == &type->children[1]) return type;
        return combine(type->kind, lhs, rhs, where);
    }

    ValueType expression(const Expr& expr, std::size_t depth) {
        work_.descend(expr.span, depth);
        work_.spend(expr.span);
        ++depth;
        switch (expr.kind()) {
        case ExprKind::nil: return {&nil};
        case ExprKind::boolean: return {&boolean};
        case ExprKind::integer: return {&integer};
        case ExprKind::floating: return {&floating};
        case ExprKind::string: return {&string};
        case ExprKind::name: {
            const auto* binding = lookup(expr.get<NameExpr>()->name, expr.span);
            return binding ? *binding : ValueType{};
        }
        case ExprKind::vararg: return {};
        case ExprKind::unary: {
            const auto& node = *expr.get<UnaryExpr>();
            const auto type = expression(*node.operand, depth).type;
            switch (node.op) {
            case TokenKind::kw_not: return {&boolean};
            case TokenKind::hash: return {named(type, "String") ? &integer : &any};
            case TokenKind::minus:
                if (named(type, "Int64") || named(type, "Float64") || named(type, "Number"))
                    return {type};
                break;
            case TokenKind::tilde:
                if (named(type, "Int64") || named(type, "Float64") || named(type, "Number"))
                    return {&integer};
                break;
            default: break;
            }
            return {};
        }
        case ExprKind::binary: {
            const auto& node = *expr.get<BinaryExpr>();
            const auto lhs = expression(*node.lhs, depth);
            const auto rhs = expression(*node.rhs, depth);
            if (node.op == TokenKind::kw_and || node.op == TokenKind::kw_or) {
                if (const auto* literal = node.lhs->get<BoolLit>())
                    return literal->value == (node.op == TokenKind::kw_and) ? rhs : lhs;
                if (named(lhs.type, "Nil"))
                    return node.op == TokenKind::kw_or ? rhs : lhs;
                if (named(lhs.type, "String") || named(lhs.type, "Int64") ||
                    named(lhs.type, "Float64") || named(lhs.type, "Number") ||
                    named(lhs.type, "Table") || lhs.type->kind == Kind::arrow ||
                    named(lhs.type, "Function"))
                    return node.op == TokenKind::kw_and ? rhs : lhs;
            }
            return {binary(node.op, lhs.type, rhs.type, expr.span)};
        }
        case ExprKind::index: {
            const auto& node = *expr.get<IndexExpr>();
            expression(*node.object, depth);
            expression(*node.key, depth);
            return {};
        }
        case ExprKind::call: {
            const auto& node = *expr.get<CallExpr>();
            const auto callee = expression(*node.callee, depth);
            return {call(callee, list(node.args, depth), expr.span)};
        }
        case ExprKind::method_call: {
            const auto& node = *expr.get<MethodCallExpr>();
            expression(*node.object, depth);
            list(node.args, depth);
            return {};
        }
        case ExprKind::function: {
            const auto& fn = *expr.get<FunctionExpr>()->function;
            const auto value = signature(fn);
            function_body(fn, value, depth);
            return value;
        }
        case ExprKind::table:
            for (const auto& field : expr.get<TableExpr>()->fields) {
                if (field.key) expression(*field.key, depth);
                expression(*field.value, depth);
            }
            return {&table};
        case ExprKind::paren: return expression(*expr.get<ParenExpr>()->inner, depth);
        }
        return {};
    }

    Type binary(TokenKind op, Type lhs, Type rhs, Span where) {
        switch (op) {
        case TokenKind::eq: case TokenKind::ne: case TokenKind::lt:
        case TokenKind::le: case TokenKind::gt: case TokenKind::ge: return &boolean;
        case TokenKind::kw_and: case TokenKind::kw_or:
            return combine(Kind::union_, lhs, rhs, where);
        default: break;
        }
        const bool lhs_numeric = named(lhs, "Number") || named(lhs, "Int64") || named(lhs, "Float64");
        const bool rhs_numeric = named(rhs, "Number") || named(rhs, "Int64") || named(rhs, "Float64");
        if (op == TokenKind::concat && (lhs_numeric || named(lhs, "String")) &&
            (rhs_numeric || named(rhs, "String"))) return &string;
        if (!lhs_numeric || !rhs_numeric) return &any;
        switch (op) {
        case TokenKind::slash: case TokenKind::caret: return &floating;
        case TokenKind::amp: case TokenKind::pipe: case TokenKind::tilde:
        case TokenKind::shl: case TokenKind::shr: return &integer;
        case TokenKind::plus: case TokenKind::minus: case TokenKind::star:
        case TokenKind::dslash: case TokenKind::percent:
            if (named(lhs, "Float64") || named(rhs, "Float64")) return &floating;
            if (named(lhs, "Int64") && named(rhs, "Int64")) return &integer;
            return &number;
        default: return &any;
        }
    }

    struct Flow {
        Type result;
        bool has_goto = false;
    };

    struct Completion {
        bool reaches_next = true;
        bool breaks = false;
    };

    Completion block(const Block& body, Flow* flow, std::size_t depth) {
        work_.descend(body.span, depth);
        Completion result;
        for (const auto& statement : body.statements) {
            const auto next = stmt(*statement, flow, depth);
            result.breaks = result.breaks || (result.reaches_next && next.breaks);
            result.reaches_next = result.reaches_next && next.reaches_next;
        }
        return result;
    }

    Completion scoped_block(const Block& body, Flow* flow, std::size_t depth) {
        scopes_.emplace_back();
        const auto result = block(body, flow, depth);
        scopes_.pop_back();
        return result;
    }

    void set(ValueType target, ValueType source, Span where, std::string_view context) {
        if (target.signature && source.signature) {
            // Lua ignores surplus arguments and pads missing ones with nil.
            for (std::size_t i = 0; i < source.signature->params.size(); ++i) {
                const Type input = i < target.signature->params.size()
                    ? target.signature->params[i] : &nil;
                require(input, source.signature->params[i], where, context);
            }
            require(source.signature->result, target.signature->result, where, context);
        } else if (target.type->kind == Kind::arrow && source.signature) {
            for (std::size_t i = 0; i < source.signature->params.size(); ++i)
                require(i == 0 ? &target.type->children[0] : &nil,
                        source.signature->params[i], where, context);
            require(source.signature->result, &target.type->children[1], where, context);
        } else if (target.signature && source.type->kind == Kind::arrow) {
            const auto& params = target.signature->params;
            require(params.empty() ? &nil : params.front(), &source.type->children[0], where, context);
            require(&source.type->children[1], target.signature->result, where, context);
        } else {
            require(source.type, target.type, where, context);
        }
    }

    Completion stmt(const Stmt& statement, Flow* flow, std::size_t depth);

    Work work_;
    Limits limits_;
    std::vector<Scope> scopes_;
    Scope globals_;
    std::deque<TypeTerm> inferred_;
    std::deque<Signature> signatures_;
};

inline Checker::Completion Checker::stmt(const Stmt& statement, Flow* flow, std::size_t depth) {
    work_.descend(statement.span, depth);
    work_.spend(statement.span);
    ++depth;
    switch (statement.kind()) {
    case StmtKind::local: {
        const auto& node = *statement.get<LocalStmt>();
        const auto values = list(node.values, depth);
        for (std::size_t i = 0; i < node.names.size(); ++i) {
            const auto& name = node.names[i];
            const auto source = values.at(i, name.span);
            ValueType local;
            if (name.type_hint) {
                local.type = hint(name.type_hint);
                set(local, source.type, source.where, "initializer");
            } else if (name.attr == LocalAttr::const_ || source.type.signature) {
                local = source.type;
            }
            bind(name.name, local, name.span);
        }
        break;
    }
    case StmtKind::assign: {
        const auto& node = *statement.get<AssignStmt>();
        const auto values = list(node.values, depth);
        for (std::size_t i = 0; i < node.targets.size(); ++i) {
            const auto& target = *node.targets[i];
            if (const auto* name = target.get<NameExpr>()) {
                if (const auto* binding = lookup(name->name, target.span)) {
                    const auto source = values.at(i, target.span);
                    set(*binding, source.type, source.where, "assignment");
                }
            } else {
                expression(target, depth);
            }
        }
        break;
    }
    case StmtKind::call:
        expression(*statement.get<CallStmt>()->call, depth);
        break;
    case StmtKind::do_:
        return scoped_block(statement.get<DoStmt>()->body, flow, depth);
    case StmtKind::while_: {
        const auto& node = *statement.get<WhileStmt>();
        expression(*node.cond, depth);
        scoped_block(node.body, flow, depth);
        break;
    }
    case StmtKind::repeat: {
        const auto& node = *statement.get<RepeatStmt>();
        scopes_.emplace_back();
        const auto completion = block(node.body, flow, depth);
        expression(*node.cond, depth);
        scopes_.pop_back();
        return {completion.reaches_next || completion.breaks, false};
    }
    case StmtKind::if_: {
        const auto& node = *statement.get<IfStmt>();
        Completion result{node.else_body == nullptr, false};
        const auto merge = [&result](Completion branch) {
            result.reaches_next = result.reaches_next || branch.reaches_next;
            result.breaks = result.breaks || branch.breaks;
        };
        for (const auto& clause : node.clauses) {
            expression(*clause.cond, depth);
            merge(scoped_block(clause.body, flow, depth));
        }
        if (node.else_body) merge(scoped_block(*node.else_body, flow, depth));
        return result;
    }
    case StmtKind::numeric_for: {
        const auto& node = *statement.get<NumericForStmt>();
        const auto init = expression(*node.init, depth).type;
        expression(*node.limit, depth);
        const auto step = node.step ? expression(*node.step, depth).type : &integer;
        Type index = &number;
        if (named(init, "Int64") && named(step, "Int64")) index = &integer;
        else if (named(init, "Float64") || named(step, "Float64") ||
                 named(init, "String") || named(step, "String")) index = &floating;
        else if (named(init, "Any") || named(step, "Any")) index = &any;
        const auto expected = hint(node.type_hint);
        if (node.type_hint) require(index, expected, node.var_span, "numeric for variable");
        scopes_.emplace_back();
        bind(node.var, {node.type_hint ? expected : index}, node.var_span);
        block(node.body, flow, depth);
        scopes_.pop_back();
        break;
    }
    case StmtKind::generic_for: {
        const auto& node = *statement.get<GenericForStmt>();
        const auto sources = list(node.values, depth);
        const auto iterator = sources.at(0, statement.span).type;
        const ResultList args{{sources.at(1, statement.span), sources.at(2, statement.span)}, false};
        const auto first = without_nil(call(iterator, args, statement.span), statement.span, 1);
        scopes_.emplace_back();
        for (std::size_t i = 0; i < node.names.size(); ++i) {
            const auto& name = node.names[i];
            const auto expected = hint(name.type_hint);
            if (name.type_hint && i == 0)
                require(first, expected, name.span, "generic for variable");
            bind(name.name, {expected}, name.span);
        }
        block(node.body, flow, depth);
        scopes_.pop_back();
        break;
    }
    case StmtKind::function_decl: {
        const auto& node = *statement.get<FunctionDeclStmt>();
        const auto type = signature(*node.function);
        if (node.path.size() == 1 && !node.has_method) {
            if (const auto* binding = lookup(node.path.front(), statement.span))
                set(*binding, type, node.path_spans.front(), "assignment");
            else if (scopes_.size() == 1 && !scopes_.front().count("_ENV") && type.signature)
                globals_.insert_or_assign(node.path.front(), type);
        }
        function_body(*node.function, type, depth);
        break;
    }
    case StmtKind::local_function: {
        const auto& node = *statement.get<LocalFunctionStmt>();
        const auto type = signature(*node.function);
        bind(node.name, type.signature ? type : ValueType{}, node.name_span);
        function_body(*node.function, type, depth);
        break;
    }
    case StmtKind::return_: {
        const auto values = list(statement.get<ReturnStmt>()->values, depth);
        if (flow && flow->result) {
            const auto value = values.at(0, statement.span);
            set({flow->result}, value.type, value.where, "return");
        }
        return {false, false};
    }
    case StmtKind::goto_:
        if (flow) flow->has_goto = true;
        break;
    case StmtKind::break_: return {false, true};
    case StmtKind::empty: case StmtKind::label: break;
    }
    return {};
}

}  // namespace detail

/// Strict subtyping; Any participates in gradual consistency only at check sites.
inline bool is_subtype(const TypeTerm& actual, const TypeTerm& expected) {
    detail::Work work(Limits{});
    work.validate(&actual);
    work.validate(&expected);
    return detail::Relation(work, actual.span, false).accepts(&actual, &expected);
}

/// Check a parsed chunk without executing it or modifying its AST.
inline void check(const Chunk& chunk, Limits limits = {}) {
    detail::Checker(limits).check(chunk);
}

}  // namespace ccamr::typing
