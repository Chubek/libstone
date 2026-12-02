#include "lua_invariant.hpp"

#include <ccamr/parser.hpp>

#include <limits>
#include <stdexcept>
#include <type_traits>

namespace dynamo::detail {
namespace {

// There is deliberately no Lua state or callback registry. CCAMR supplies only
// bounded parsing; this interpreter has no executable values or mutation path.
using View = std::variant<const SsaProgram *, const SsaParameter *, const SsaBlock *,
                          const SsaInstruction *, const SsaOperand *, const SsaIncoming *,
                          const std::vector<SsaParameter> *, const std::vector<SsaBlock> *,
                          const std::vector<SsaInstruction> *, const std::vector<SsaOperand> *,
                          const std::vector<SsaIncoming> *, const std::vector<std::string> *>;
using Value = std::variant<std::monostate, bool, std::int64_t, std::string_view, View>;

[[noreturn]] void error(const std::string &message) {
    throw std::runtime_error(message);
}

void step(LuaInvariantBudget &budget) {
    if (!budget.steps) error("Lua predicate resource limit: AST step budget exhausted");
    --budget.steps;
}

Value string(std::string_view bytes) {
    // Bounds comparison and # costs without copying SSA strings or truncating.
    if (bytes.size() > 8192) error("Lua predicate resource limit: accessed string exceeds 8192 bytes");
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
void validate(const ccamr::Expr &expr, LuaInvariantBudget &budget) {
    step(budget);
    if (expr.get<ccamr::NilLit>() || expr.get<ccamr::BoolLit>() ||
        expr.get<ccamr::IntLit>() || expr.get<ccamr::StringLit>()) return;
    if (const auto *name = expr.get<ccamr::NameExpr>()) {
        if (name->name != "program") error("unsupported name: only program is available");
        return;
    }
    if (const auto *paren = expr.get<ccamr::ParenExpr>()) return validate(*paren->inner, budget);
    if (const auto *unary = expr.get<ccamr::UnaryExpr>()) {
        using enum ccamr::TokenKind;
        if (unary->op != kw_not && unary->op != hash && unary->op != minus)
            error("unsupported Lua unary operator");
        return validate(*unary->operand, budget);
    }
    if (const auto *binary = expr.get<ccamr::BinaryExpr>()) {
        if (!binary_supported(binary->op)) error("unsupported Lua binary operator");
        validate(*binary->lhs, budget);
        return validate(*binary->rhs, budget);
    }
    if (const auto *access = expr.get<ccamr::IndexExpr>()) {
        validate(*access->object, budget);
        return validate(*access->key, budget);
    }
    error("unsupported Lua expression (calls, functions, constructors, floats and varargs are forbidden)");
}

Value evaluate(const ccamr::Expr &expr, const SsaProgram &program, LuaInvariantBudget &budget) {
    step(budget);
    if (expr.get<ccamr::NilLit>()) return {};
    if (const auto *b = expr.get<ccamr::BoolLit>()) return b->value;
    if (const auto *i = expr.get<ccamr::IntLit>()) return i->value;
    if (const auto *s = expr.get<ccamr::StringLit>()) return string(s->bytes);
    if (expr.get<ccamr::NameExpr>()) return view(program); // Validated name.
    if (const auto *p = expr.get<ccamr::ParenExpr>()) return evaluate(*p->inner, program, budget);
    if (const auto *u = expr.get<ccamr::UnaryExpr>()) {
        const auto operand = evaluate(*u->operand, program, budget);
        if (u->op == ccamr::TokenKind::kw_not) return !truthy(operand);
        if (u->op == ccamr::TokenKind::hash) return length(operand);
        const auto *i = std::get_if<std::int64_t>(&operand);
        if (!i) error("unary minus requires an integer");
        if (*i == std::numeric_limits<std::int64_t>::min()) error("integer negation overflow");
        return -*i;
    }
    if (const auto *access = expr.get<ccamr::IndexExpr>()) {
        const auto object = evaluate(*access->object, program, budget);
        const auto key = evaluate(*access->key, program, budget);
        return index(object, key);
    }
    const auto &binary = *expr.get<ccamr::BinaryExpr>(); // Validated operator.
    using enum ccamr::TokenKind;
    const auto lhs = evaluate(*binary.lhs, program, budget);
    if (binary.op == kw_and && !truthy(lhs)) return lhs;
    if (binary.op == kw_or && truthy(lhs)) return lhs;
    const auto rhs = evaluate(*binary.rhs, program, budget);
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
        step(budget);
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
        validate(*ret->values.front(), budget);
        const auto value = evaluate(*ret->values.front(), program, budget);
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

} // namespace dynamo::detail
