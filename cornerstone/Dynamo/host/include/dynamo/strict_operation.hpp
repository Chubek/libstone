// The replayable wire representation of a bound scalar operation.
#ifndef DYNAMO_STRICT_OPERATION_HPP
#define DYNAMO_STRICT_OPERATION_HPP

#include <dynamo/normalize.hpp>
#include <dynamo/semantic_ext.hpp>

namespace dynamo::sem::a10::strict {

inline constexpr char kStrictOperationProtocol[] = "dynamo.strict-operation/v1";

namespace operation_detail {

inline bool scalar_type(const Type &type) {
    return type.width > 0 && type.width <= 64 &&
           (type.kind == TypeKind::Int || type.kind == TypeKind::Bits ||
            (type.kind == TypeKind::Bool && type.width == 1));
}

inline bool instantiate(SemExpr &expr, const std::map<std::string, SemExpr> &bindings) {
    if (normalize::is_unsafe_op(expr.op)) return false;
    if (expr.op == Op::Var) {
        const auto it = bindings.find(expr.name);
        if (it == bindings.end() || it->second.width != expr.width) return false;
        expr = it->second;
    }
    for (auto &arg : expr.args)
        if (!instantiate(arg, bindings)) return false;
    return true;
}

} // namespace operation_detail

// No claimed term or effect summary is used as evidence. Decode the exact
// target representation, validate its declaration and instantiate its
// semantics using only canonical, width-matched constant or variable operands.
inline bool derive_operation_semantics(std::string_view payload, SemExpr &out, std::string &why) {
    const auto fail = [&](const char *detail) {
        why = detail;
        return false;
    };
    try {
        const auto doc = json::parse(payload);
        const auto *model_doc = doc.get("model");
        const auto *args = doc.get("bindings");
        if (doc.k != json::J::K::Obj || doc.obj.size() != 4 ||
            doc.str("protocol") != kStrictOperationProtocol || doc.str("operation").empty() ||
            !model_doc || model_doc->k != json::J::K::Obj || !args || args->k != json::J::K::Obj)
            return fail("expected a closed dynamo.strict-operation/v1 payload");

        const std::string canonical = json::write(*model_doc);
        const auto model = SemanticModel::from_json(canonical);
        if (model.to_json() != canonical || !a01::validate_strict(model).ok())
            return fail("operation model is not a valid canonical semantic model");

        const auto *decl = model.find(doc.str("operation"));
        if (!decl || decl->effects.bits != static_cast<std::uint32_t>(Effect::Pure) ||
            decl->results.size() != 1 || !operation_detail::scalar_type(decl->results.front().type) ||
            decl->semantics.width != decl->results.front().type.width ||
            args->obj.size() != decl->operands.size())
            return fail("operation is not a pure scalar application with a matching result and operands");

        // Restrict constraints to the static cases checked here. In particular,
        // relational operand restrictions cannot shrink the quantified domain.
        for (const auto &constraint : decl->constraints) {
            if (constraint.kind != TypeConstraint::Kind::Equal &&
                constraint.kind != TypeConstraint::Kind::SameWidth &&
                constraint.kind != TypeConstraint::Kind::Integer)
                return fail("operation has an unsupported operand constraint");
            if (constraint.indices.empty()) return fail("empty operand constraint");
            const auto &first = decl->operands.at(constraint.indices.front()).type;
            for (const auto index : constraint.indices) {
                const auto &type = decl->operands.at(index).type;
                if ((constraint.kind == TypeConstraint::Kind::Equal && type != first) ||
                    (constraint.kind == TypeConstraint::Kind::SameWidth && type.width != first.width) ||
                    (constraint.kind == TypeConstraint::Kind::Integer && type.kind != TypeKind::Int))
                    return fail("operation operand types do not satisfy their declaration");
            }
        }

        std::map<std::string, SemExpr> bindings;
        for (const auto &operand : decl->operands) {
            const auto *encoded = args->get(operand.name);
            if (!encoded || encoded->k != json::J::K::Str ||
                !operation_detail::scalar_type(operand.type))
                return fail("operation is missing a scalar operand binding");
            auto expr = sexp_to_expr(encoded->s);
            if ((expr.op != Op::Var && expr.op != Op::Const) || !expr.args.empty() ||
                (expr.op == Op::Var && expr.name.empty()) || expr.width != operand.type.width ||
                expr_to_sexp(expr) != encoded->s || !bindings.emplace(operand.name, expr).second)
                return fail("operation operand binding is not canonical at its declared width");
        }

        SemExpr term = decl->semantics;
        if (!operation_detail::instantiate(term, bindings))
            return fail("operation body is not total and effect-free over its declared operands");
        out = std::move(term);
        why.clear();
        return true;
    } catch (const std::exception &error) {
        why = std::string("malformed operation application: ") + error.what();
        return false;
    }
}

} // namespace dynamo::sem::a10::strict

#endif
