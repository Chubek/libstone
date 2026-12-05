#include "lua_invariant.hpp"
#include "facet_callback.hpp"

#include <ccamr/parser.hpp>

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace dynamo::detail {
namespace {

// CCAMR supplies bounded syntax; this interpreter has no executable values,
// mutable objects, Lua globals, or host library.
using View = std::variant<const SsaProgram *, const SsaParameter *, const SsaBlock *,
                          const SsaInstruction *, const SsaOperand *, const SsaIncoming *,
                          const std::vector<SsaParameter> *, const std::vector<SsaBlock> *,
                          const std::vector<SsaInstruction> *, const std::vector<SsaOperand> *,
                          const std::vector<SsaIncoming> *, const std::vector<std::string> *,
                          const FacetCallbackFields *>;
using Value = std::variant<std::monostate, bool, std::int64_t, std::string_view, View>;

struct Bindings {
    const SsaProgram *program = nullptr;
    const FacetCallbackFields *input = nullptr;
    const FacetCallbackFields *imports = nullptr;

    Value get(std::string_view name) const {
        if (name == "program" && program) return View{program};
        if (name == "input" && input) return View{input};
        if (name == "imports" && imports) return View{imports};
        return {};
    }
};

struct LuaFailure : std::runtime_error {
    FacetCallbackStatus status;
    LuaFailure(FacetCallbackStatus status, const std::string &message)
        : std::runtime_error(message), status(status) {}
};

struct Work {
    std::size_t &steps;
    std::size_t max_string_bytes = 8192;
    std::stop_token stop = {};
};

[[noreturn]] void error(const std::string &message) {
    throw std::runtime_error(message);
}

void check_stop(const Work &work) {
    if (work.stop.stop_requested())
        throw LuaFailure(FacetCallbackStatus::cancelled, "callback cancelled");
}

void step(const Work &work) {
    check_stop(work);
    if (!work.steps)
        throw LuaFailure(FacetCallbackStatus::resource_limit, "Lua predicate resource limit: AST step budget exhausted");
    --work.steps;
}

Value string(std::string_view bytes, std::size_t limit = 8192) {
    // Bounds comparison and # costs without copying SSA strings or truncating.
    if (bytes.size() > limit)
        throw LuaFailure(FacetCallbackStatus::resource_limit,
                         "Lua predicate resource limit: accessed string exceeds " + std::to_string(limit) + " bytes");
    return bytes;
}

template<class T> Value view(const T &record) { return View{&record}; }

Value field(const SsaProgram &p, std::string_view key) {
    if (key == "ir") return string(p.ir);
    if (key == "entry") return string(p.entry);
    if (key == "parameters") return view(p.parameters);
    if (key == "blocks") return view(p.blocks);
    error("unsupported program field");
}

Value field(const SsaParameter &p, std::string_view key) {
    if (key == "id") return string(p.id);
    if (key == "type") return string(p.type);
    error("unsupported parameter field");
}

Value field(const SsaBlock &b, std::string_view key) {
    if (key == "id") return string(b.id);
    if (key == "instructions") return view(b.instructions);
    error("unsupported block field");
}

Value field(const SsaInstruction &i, std::string_view key) {
    if (key == "op") return string(i.op);
    if (key == "result") return i.result ? string(*i.result) : Value{};
    if (key == "type") return i.type ? string(*i.type) : Value{};
    if (key == "args") return view(i.args);
    if (key == "targets") return view(i.targets);
    if (key == "incoming") return view(i.incoming);
    error("unsupported instruction field");
}

Value field(const SsaOperand &o, std::string_view key) {
    if (key == "ref") {
        const auto *ref = std::get_if<std::string>(&o.value);
        return ref ? string(*ref) : Value{};
    }
    if (key == "imm") {
        const auto *imm = std::get_if<std::int64_t>(&o.value);
        return imm ? Value{*imm} : Value{};
    }
    if (key == "type") return o.type.empty() ? Value{} : string(o.type);
    error("unsupported operand field");
}

Value field(const SsaIncoming &i, std::string_view key) {
    if (key == "block") return string(i.block);
    if (key == "value") return view(i.value);
    error("unsupported phi incoming field");
}

template<class T> constexpr bool array = false;
template<class T> constexpr bool array<std::vector<T>> = true;

Value index(const Value &object, const Value &key) {
    const auto *record = std::get_if<View>(&object);
    if (!record) error("index requires an SSA record or array");
    return std::visit([&](auto ptr) -> Value {
        using T = std::remove_cv_t<std::remove_pointer_t<decltype(ptr)>>;
        if constexpr (array<T>) {
            const auto *n = std::get_if<std::int64_t>(&key);
            if (!n) error("SSA array index must be an integer");
            if (*n < 1 || static_cast<std::uint64_t>(*n) > ptr->size()) return {};
            const auto &item = (*ptr)[static_cast<std::size_t>(*n - 1)];
            if constexpr (std::is_same_v<typename T::value_type, std::string>) return string(item);
            else return view(item);
        } else if constexpr (std::is_same_v<T, FacetCallbackFields>) {
            const auto *name = std::get_if<std::string_view>(&key);
            if (!name) error("callback record index must be a field string");
            const auto it = ptr->find(*name);
            if (it == ptr->end()) error("unknown callback record field");
            return std::visit([](const auto &scalar) -> Value {
                if constexpr (std::is_same_v<std::decay_t<decltype(scalar)>, std::string>)
                    return string(scalar);
                else return scalar;
            }, it->second);
        } else {
            const auto *name = std::get_if<std::string_view>(&key);
            if (!name) error("SSA record index must be a field string");
            return field(*ptr, *name);
        }
    }, *record);
}

Value length(const Value &value) {
    if (const auto *bytes = std::get_if<std::string_view>(&value))
        return static_cast<std::int64_t>(bytes->size());
    if (const auto *record = std::get_if<View>(&value)) {
        return std::visit([](auto ptr) -> Value {
            using T = std::remove_cv_t<std::remove_pointer_t<decltype(ptr)>>;
            if constexpr (array<T>) return static_cast<std::int64_t>(ptr->size());
            else error("length requires an SSA array or string");
        }, *record);
    }
    error("length requires an SSA array or string");
}

bool truthy(const Value &value) {
    if (std::holds_alternative<std::monostate>(value)) return false;
    const auto *boolean = std::get_if<bool>(&value);
    return !boolean || *boolean;
}

bool binary_supported(ccamr::TokenKind op) {
    using enum ccamr::TokenKind;
    return op == kw_and || op == kw_or || op == eq || op == ne ||
           op == lt || op == le || op == gt || op == ge;
}

// Validate the WHOLE expression before interpreting it, including branches
// that Lua short-circuit evaluation would skip. No hidden calls or functions.
void validate(const ccamr::Expr &expr, const Bindings &bindings, const Work &work) {
    step(work);
    if (const auto *literal = expr.get<ccamr::StringLit>()) {
        string(literal->bytes, work.max_string_bytes);
        return;
    }
    if (expr.get<ccamr::NilLit>() || expr.get<ccamr::BoolLit>() ||
        expr.get<ccamr::IntLit>()) return;
    if (const auto *name = expr.get<ccamr::NameExpr>()) {
        if (!std::holds_alternative<View>(bindings.get(name->name)))
            throw LuaFailure(FacetCallbackStatus::capability_denied,
                             bindings.program ? "unsupported name: only program is available"
                                              : "unsupported name: not a permitted callback binding");
        return;
    }
    if (const auto *paren = expr.get<ccamr::ParenExpr>()) return validate(*paren->inner, bindings, work);
    if (const auto *unary = expr.get<ccamr::UnaryExpr>()) {
        using enum ccamr::TokenKind;
        if (unary->op != kw_not && unary->op != hash && unary->op != minus)
            error("unsupported Lua unary operator");
        return validate(*unary->operand, bindings, work);
    }
    if (const auto *binary = expr.get<ccamr::BinaryExpr>()) {
        if (!binary_supported(binary->op)) error("unsupported Lua binary operator");
        validate(*binary->lhs, bindings, work);
        return validate(*binary->rhs, bindings, work);
    }
    if (const auto *access = expr.get<ccamr::IndexExpr>()) {
        validate(*access->object, bindings, work);
        return validate(*access->key, bindings, work);
    }
    throw LuaFailure(FacetCallbackStatus::capability_denied,
                     "unsupported Lua expression (calls, functions, constructors, floats and varargs are forbidden)");
}

Value evaluate(const ccamr::Expr &expr, const Bindings &bindings, const Work &work) {
    step(work);
    if (expr.get<ccamr::NilLit>()) return {};
    if (const auto *b = expr.get<ccamr::BoolLit>()) return b->value;
    if (const auto *i = expr.get<ccamr::IntLit>()) return i->value;
    if (const auto *s = expr.get<ccamr::StringLit>()) return string(s->bytes, work.max_string_bytes);
    if (const auto *name = expr.get<ccamr::NameExpr>()) return bindings.get(name->name);
    if (const auto *p = expr.get<ccamr::ParenExpr>()) return evaluate(*p->inner, bindings, work);
    if (const auto *u = expr.get<ccamr::UnaryExpr>()) {
        const auto operand = evaluate(*u->operand, bindings, work);
        if (u->op == ccamr::TokenKind::kw_not) return !truthy(operand);
        if (u->op == ccamr::TokenKind::hash) return length(operand);
        const auto *i = std::get_if<std::int64_t>(&operand);
        if (!i) error("unary minus requires an integer");
        if (*i == std::numeric_limits<std::int64_t>::min()) error("integer negation overflow");
        return -*i;
    }
    if (const auto *access = expr.get<ccamr::IndexExpr>()) {
        const auto object = evaluate(*access->object, bindings, work);
        const auto key = evaluate(*access->key, bindings, work);
        return index(object, key);
    }
    const auto &binary = *expr.get<ccamr::BinaryExpr>(); // Validated operator.
    using enum ccamr::TokenKind;
    const auto lhs = evaluate(*binary.lhs, bindings, work);
    if (binary.op == kw_and && !truthy(lhs)) return lhs;
    if (binary.op == kw_or && truthy(lhs)) return lhs;
    const auto rhs = evaluate(*binary.rhs, bindings, work);
    if (binary.op == kw_and || binary.op == kw_or) return rhs;
    if (binary.op == eq) return lhs == rhs;
    if (binary.op == ne) return lhs != rhs;
    const auto *a = std::get_if<std::int64_t>(&lhs);
    const auto *b = std::get_if<std::int64_t>(&rhs);
    if (!a || !b) error("ordered comparison requires two integers");
    switch (binary.op) {
    case lt: return *a < *b;
    case le: return *a <= *b;
    case gt: return *a > *b;
    case ge: return *a >= *b;
    default: error("unsupported Lua binary operator");
    }
}

} // namespace

InvariantResult evaluate_lua_invariant(const SsaProgram &program, const Invariant &entry,
                                       LuaInvariantBudget &budget) {
    InvariantResult result{entry.name, entry.kind, InvariantStatus::unknown, {}};
    try {
        const Work work{budget.steps};
        step(work);
        const auto &source = *entry.source;
        if (source.size() > 8192 || source.size() > budget.source_bytes)
            error("Lua predicate resource limit: source byte budget exceeded");
        budget.source_bytes -= source.size();
        ccamr::Limits limits;
        limits.source_bytes = 8192;
        limits.tokens = 512;
        limits.nesting = 32;
        limits.locals = 0;
        limits.string_bytes = 8192;
        limits.comment_bytes = 8192;
        limits.long_bracket_level = 8;
        const auto chunk = ccamr::parse(source, limits);
        if (!chunk.directives.empty()) error("unsupported CCAMR directives in Lua predicate");
        if (chunk.body.statements.size() != 1)
            error("Lua predicate must contain exactly return EXPR");
        const auto *ret = chunk.body.statements.front()->get<ccamr::ReturnStmt>();
        if (!ret || ret->values.size() != 1) error("Lua predicate must contain exactly return EXPR");
        const Bindings bindings{&program};
        validate(*ret->values.front(), bindings, work);
        const auto value = evaluate(*ret->values.front(), bindings, work);
        const auto *boolean = std::get_if<bool>(&value);
        if (!boolean) error("Lua predicate must return a boolean");
        result.status = *boolean ? InvariantStatus::satisfied : InvariantStatus::violated;
        result.detail = *boolean ? "restricted Lua predicate returned true" : "restricted Lua predicate returned false";
    } catch (const ccamr::Error &e) {
        result.detail = std::string(e.category() == ccamr::ErrorCategory::limit
            ? "Lua predicate resource limit: " : "Lua predicate parse error: ") + e.what();
    } catch (const std::exception &e) {
        result.detail = std::string("Lua predicate error: ") + e.what();
    }
    return result;
}

namespace {

bool matches(FacetCallbackType type, const FacetCallbackScalar &scalar) {
    using enum FacetCallbackType;
    switch (type) {
    case boolean: return std::holds_alternative<bool>(scalar);
    case integer: return std::holds_alternative<std::int64_t>(scalar);
    case string: return std::holds_alternative<std::string>(scalar);
    }
    return false;
}

void check_fields(const FacetCallbackSchema &schema, const FacetCallbackFields &values,
                  const Work &work, std::string_view label) {
    if (values.size() > facet_callback_max_fields)
        throw LuaFailure(FacetCallbackStatus::resource_limit, "too many callback fields");
    if (schema.size() != values.size())
        throw LuaFailure(FacetCallbackStatus::schema_mismatch, "unexpected " + std::string(label) + " field count");
    for (const auto &[name, type] : schema) {
        step(work);
        const auto it = values.find(name);
        if (it == values.end() || !matches(type, it->second))
            throw LuaFailure(FacetCallbackStatus::schema_mismatch,
                             std::string(label) + "." + name + " requires " + std::string(to_string(type)));
        if (const auto *bytes = std::get_if<std::string>(&it->second))
            string(*bytes, work.max_string_bytes);
    }
}

} // namespace

FacetCallbackResult execute_callback(const FacetCallback &callback, const FacetCallbackCall &call,
                                     const FacetCallbackOptions &options) {
    using enum FacetCallbackStatus;
    const auto &signature = callback.signature;
    auto steps = std::min(options.max_steps, std::size_t{8192});
    const Work work{steps, std::min(options.max_string_bytes, std::size_t{8192}), options.stop};
    try {
        step(work);
        if ((!signature.imports.empty() || !call.imports.empty()) && !options.allow_imports)
            throw LuaFailure(capability_denied, "callback imports require an explicit host grant");
        check_fields(signature.inputs, call.inputs, work, "input");
        check_fields(signature.imports, call.imports, work, "imports");
        const auto &body = callback.expression->get<ccamr::FunctionExpr>()->function->body;
        const auto *ret = body.statements.size() == 1
            ? body.statements.front()->get<ccamr::ReturnStmt>() : nullptr;
        if (!ret || ret->values.size() != 1)
            throw LuaFailure(capability_denied, "callback body must contain exactly return EXPR");
        const Bindings bindings{nullptr, &call.inputs, signature.imports.empty() ? nullptr : &call.imports};
        validate(*ret->values.front(), bindings, work);
        const auto value = evaluate(*ret->values.front(), bindings, work);
        auto scalar = std::visit([](const auto &v) -> std::optional<FacetCallbackScalar> {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, std::string_view>) return std::string(v);
            else if constexpr (std::is_same_v<T, bool> || std::is_same_v<T, std::int64_t>) return v;
            else return std::nullopt;
        }, value);
        if (!scalar || !matches(signature.output, *scalar))
            throw LuaFailure(schema_mismatch, "callback output requires " + std::string(to_string(signature.output)));
        check_stop(work);
        return {ok, std::move(scalar), {}};
    } catch (const LuaFailure &e) {
        return {e.status, std::nullopt, e.what()};
    } catch (const std::runtime_error &e) {
        return {evaluation_error, std::nullopt, e.what()};
    }
}

} // namespace dynamo::detail
