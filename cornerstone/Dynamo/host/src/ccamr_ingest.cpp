#include "ccamr_ingest.hpp"

#include <dynamo/ldynamo.hpp>

#include <ccamr/ast_sexpr.hpp>
#include <ccamr/parser.hpp>

#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace dynamo {
namespace {

[[noreturn]] void fail(std::string_view source_name, ccamr::Span span, std::string_view message)
{
    const auto& begin = span.begin;
    throw std::runtime_error(std::string(source_name.empty() ? "<source>" : source_name) + ":"
                             + std::to_string(begin.line) + ":" + std::to_string(begin.column)
                             + ": " + std::string(message));
}

const ccamr::Expr& unparen(const ccamr::Expr& expression)
{
    const auto* node = &expression;
    while (const auto* paren = node->get<ccamr::ParenExpr>()) {
        node = paren->inner.get();
    }
    return *node;
}

struct Local {
    CcamrValue value;
    bool typing_module = false;
};

class ProfileReader {
public:
    explicit ProfileReader(ParsedCcamr& parsed) : parsed_(parsed) {}

    CcamrValue read()
    {
        for (const auto& stmt : parsed_.ast.body.statements) {
            if (const auto* declaration = stmt->get<ccamr::LocalStmt>()) {
                read_local(*declaration, stmt->span);
            } else if (const auto* result = stmt->get<ccamr::ReturnStmt>()) {
                return read_return(*result, stmt->span);
            } else if (!stmt->get<ccamr::EmptyStmt>()) {
                error(stmt->span, "expected a local declaration or a returned profile table");
            }
        }
        error(parsed_.ast.span, "missing returned profile table");
    }

private:
    [[noreturn]] void error(ccamr::Span span, std::string_view message) const
    {
        fail(parsed_.source.name(), span, message);
    }

    Local* lookup(const ccamr::Expr& expression)
    {
        const auto* name = unparen(expression).get<ccamr::NameExpr>();
        if (!name) {
            return nullptr;
        }
        const auto local = locals_.find(name->name);
        return local == locals_.end() ? nullptr : &local->second;
    }

    bool is_typing_import(const ccamr::CallExpr& call) const
    {
        const auto* callee = unparen(*call.callee).get<ccamr::NameExpr>();
        if (!callee || callee->name != "require" || call.args.size() != 1
            || locals_.count("require") || locals_.count("_ENV")) {
            return false;
        }
        const auto* module = unparen(*call.args.front()).get<ccamr::StringLit>();
        return module && module->bytes == "typing";
    }

    bool is_new_term(const ccamr::CallExpr& call)
    {
        const auto* index = unparen(*call.callee).get<ccamr::IndexExpr>();
        if (!index) {
            return false;
        }
        const auto* member = unparen(*index->key).get<ccamr::StringLit>();
        const auto* module = lookup(*index->object);
        return member && member->bytes == "NewTerm" && module && module->typing_module;
    }

    CcamrValue read_term(const ccamr::LocalDecl& declaration, const ccamr::Expr& expression,
                         const ccamr::CallExpr& call)
    {
        if (call.args.empty() || call.args.size() > 2) {
            error(expression.span, "expected typing.NewTerm(name[, validator])");
        }
        const auto* name = unparen(*call.args.front()).get<ccamr::StringLit>();
        if (!name || name->bytes.empty()) {
            error(call.args.front()->span, "expected a nonempty string literal for the term name");
        }
        const ccamr::Expr* validator = nullptr;
        if (call.args.size() == 2) {
            const auto& argument = *call.args[1];
            const auto& node = unparen(argument);
            if (node.get<ccamr::FunctionExpr>()) {
                validator = &argument;
            } else if (!node.get<ccamr::NilLit>()) {
                error(argument.span, "expected an inline function or nil for the term validator");
            }
        }
        parsed_.terms.push_back({declaration.name, name->bytes, expression.span, validator});
        CcamrValue value;
        value.kind = CcamrKind::term;
        value.span = expression.span;
        value.text = name->bytes;
        value.expression = &expression;
        return value;
    }

    void read_local(const ccamr::LocalStmt& declaration, ccamr::Span span)
    {
        if (declaration.names.size() != 1 || declaration.values.size() != 1) {
            error(span, "expected one local name and one initializer");
        }
        const auto& name = declaration.names.front();
        if (name.attr == ccamr::LocalAttr::close) {
            error(name.attr_span, "to-be-closed locals are unsupported in profile descriptions");
        }
        const auto& expression = *declaration.values.front();
        const auto* call = unparen(expression).get<ccamr::CallExpr>();
        Local local;
        if (call && is_typing_import(*call)) {
            local.typing_module = true;
        } else if (call && is_new_term(*call)) {
            local.value = read_term(name, expression, *call);
        } else {
            local.value = read_value(expression);
            if (local.value.kind == CcamrKind::opaque) {
                error(expression.span, "unsupported local initializer in profile description");
            }
        }
        locals_.insert_or_assign(name.name, std::move(local));
    }

    CcamrValue read_return(const ccamr::ReturnStmt& result, ccamr::Span span)
    {
        if (result.values.size() != 1) {
            error(span, "expected exactly one returned profile table");
        }
        const auto& expression = *result.values.front();
        auto* local = lookup(expression);
        if (local && local->value.kind == CcamrKind::table) {
            return std::move(local->value);
        }
        if (unparen(expression).get<ccamr::TableExpr>()) {
            return read_value(expression);
        }
        error(expression.span, "expected a table literal or a local initialized with one");
    }

    CcamrValue read_value(const ccamr::Expr& expression)
    {
        CcamrValue value;
        value.span = expression.span;
        value.expression = &expression;
        const auto& node = unparen(expression);
        switch (node.kind()) {
        case ccamr::ExprKind::nil:
            break;
        case ccamr::ExprKind::boolean:
            value.kind = CcamrKind::boolean;
            value.boolean = node.get<ccamr::BoolLit>()->value;
            break;
        case ccamr::ExprKind::integer:
            value.kind = CcamrKind::integer;
            value.integer = node.get<ccamr::IntLit>()->value;
            break;
        case ccamr::ExprKind::floating:
            value.kind = CcamrKind::floating;
            value.floating = node.get<ccamr::FloatLit>()->value;
            break;
        case ccamr::ExprKind::string:
            value.kind = CcamrKind::string;
            value.text = node.get<ccamr::StringLit>()->bytes;
            break;
        case ccamr::ExprKind::function:
            value.kind = CcamrKind::function;
            break;
        case ccamr::ExprKind::table:
            value.kind = CcamrKind::table;
            for (const auto& field : node.get<ccamr::TableExpr>()->fields) {
                auto name = field.name;
                if (field.key) {
                    if (const auto* string = unparen(*field.key).get<ccamr::StringLit>()) {
                        name = string->bytes;
                    }
                }
                value.fields.push_back({field.kind, std::move(name), field.span,
                                        read_value(*field.value), field.key.get()});
            }
            break;
        case ccamr::ExprKind::name: {
            const auto* local = lookup(node);
            if (local && local->value.kind == CcamrKind::term) {
                value.kind = CcamrKind::term;
                value.text = local->value.text;
            } else {
                value.kind = CcamrKind::opaque;
            }
            break;
        }
        case ccamr::ExprKind::unary:
            read_negated_literal(*node.get<ccamr::UnaryExpr>(), value);
            break;
        default:
            value.kind = CcamrKind::opaque;
            break;
        }
        return value;
    }

    static void read_negated_literal(const ccamr::UnaryExpr& unary, CcamrValue& value)
    {
        value.kind = CcamrKind::opaque;
        if (unary.op != ccamr::TokenKind::minus) {
            return;
        }
        const auto& operand = unparen(*unary.operand);
        if (const auto* integer = operand.get<ccamr::IntLit>()) {
            value.kind = CcamrKind::integer;
            // Lua integer negation wraps, including the minimum value.
            constexpr auto minimum = std::numeric_limits<std::int64_t>::min();
            value.integer = integer->value == minimum ? minimum : -integer->value;
        } else if (const auto* floating = operand.get<ccamr::FloatLit>()) {
            value.kind = CcamrKind::floating;
            value.floating = -floating->value;
        }
    }

    ParsedCcamr& parsed_;
    std::unordered_map<std::string_view, Local> locals_;
};

} // namespace

ParsedCcamr ingest_ccamr(std::string_view source, std::string_view source_name)
{
    ParsedCcamr parsed;
    try {
        ccamr::Limits limits;
        limits.source_bytes = ccamr_max_source_bytes;
        limits.tokens = 8192;
        limits.nesting = 64;
        limits.locals = 256;
        limits.string_bytes = 16384;
        limits.comment_bytes = ccamr_max_source_bytes;
        limits.long_bracket_level = 16;
        parsed.ast = ccamr::parse(source, limits);
    } catch (const ccamr::Error& error) {
        fail(source_name, error.where(), std::string(ccamr::to_string(error.category()))
                                        + ": " + error.what());
    }
    parsed.source = ccamr::SourceFile::from_string(source_name, std::string(source));
    parsed.profile = ProfileReader(parsed).read();
    ccamr::sexpr::Options options;
    options.spans = true;
    parsed.serialized_ast = ccamr::sexpr::serialize(parsed.ast, options);
    return parsed;
}

} // namespace dynamo
