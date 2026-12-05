#ifndef DYNAMO_DETAIL_C11_SCALAR_HPP
#define DYNAMO_DETAIL_C11_SCALAR_HPP

#include <dynamo/semantic.hpp>

namespace dynamo::sem::a03::detail {

inline unsigned scalar_width(const Type &t) {
    if (t.kind == TypeKind::Bool && t == t_bool()) return 1;
    if ((t.kind == TypeKind::Int || t.kind == TypeKind::Bits) && is_value_width(t.width))
        return t.width;
    return 0;
}

inline bool constraints_hold(const OperationDecl &op) {
    for (const auto &c : op.constraints) {
        std::vector<Type> types;
        for (auto index : c.indices) {
            if (index >= op.operands.size()) return false;
            types.push_back(op.operands[index].type);
        }
        for (std::size_t i = 0; i < types.size(); ++i) {
            const auto &t = types[i];
            switch (c.kind) {
            case TypeConstraint::Kind::Equal:
                if (t != types.front()) return false;
                break;
            case TypeConstraint::Kind::SameWidth:
                if (t.width != types.front().width) return false;
                break;
            case TypeConstraint::Kind::Integer:
                if (t.kind != TypeKind::Int && t.kind != TypeKind::Bits) return false;
                break;
            case TypeConstraint::Kind::WidthIn:
                if (!c.widths.empty() &&
                    std::find(c.widths.begin(), c.widths.end(), t.width) == c.widths.end())
                    return false;
                break;
            case TypeConstraint::Kind::Distinct:
                for (std::size_t j = 0; j < i; ++j)
                    if (t == types[j]) return false;
                break;
            }
        }
    }
    return true;
}

// Lower total scalar SemExpr primitives, never dialect operation names. Keep
// C arithmetic unsigned and use the canonical evaluator's conversion widths.
inline std::string scalar_expr(const SemExpr &e, const OperationDecl &op,
                               const std::string &prefix, std::size_t &remaining,
                               unsigned depth = 0) {
    if (remaining == 0 || depth > 64 || !is_value_width(e.width) || e.args.size() > 3)
        return {};
    --remaining;
    auto literal = [](std::uint64_t value) { return "UINT64_C(" + std::to_string(value) + ")"; };
    auto crop = [&](const std::string &s, unsigned width) {
        return "(" + s + " & " + literal(mask_of(width)) + ")";
    };
    std::vector<std::string> args;
    for (const auto &child : e.args) {
        auto code = scalar_expr(child, op, prefix, remaining, depth + 1);
        if (code.empty()) return {};
        args.push_back(std::move(code));
    }
    if (args.empty()) {
        if (e.op == Op::Const) return literal(convert_to_width(e.imm, e.width));
        if (e.op == Op::Var) {
            for (std::size_t i = 0; i < op.operands.size(); ++i)
                if (op.operands[i].name == e.name && scalar_width(op.operands[i].type) == e.width)
                    return crop("args[" + std::to_string(i) + "]", e.width);
        }
        return {};
    }
    if (args.size() == 1) {
        switch (e.op) {
        case Op::Not: return crop("~" + args[0], e.width);
        case Op::Neg: return crop("(UINT64_C(0) - " + args[0] + ")", e.width);
        case Op::Zext: case Op::Trunc: case Op::Bitcast:
            return crop(args[0], e.width);
        case Op::Sext:
            return crop(prefix + "sign_extend(" + args[0] + ", " +
                        std::to_string(e.args[0].width) + ")", e.width);
        default: return {};
        }
    }
    if (args.size() == 3) {
        if (e.op != Op::Select || e.args[1].width != e.width || e.args[2].width != e.width)
            return {};
        return "(" + args[0] + " ? " + args[1] + " : " + args[2] + ")";
    }
    if (is_shift_op(e.op)) {
        const unsigned kind = e.op == Op::Shl ? 0 : (e.op == Op::LShr ? 1 : 2);
        return prefix + "shift(" + args[0] + ", " + args[1] + ", " +
               std::to_string(e.width) + ", " + std::to_string(kind) + ")";
    }
    const char *token = nullptr;
    switch (e.op) {
    case Op::Add: token = "+"; break;
    case Op::Sub: token = "-"; break;
    case Op::Mul: token = "*"; break;
    case Op::And: token = "&"; break;
    case Op::Or: token = "|"; break;
    case Op::Xor: token = "^"; break;
    case Op::Eq: token = "=="; break;
    case Op::Ne: token = "!="; break;
    case Op::ULT: case Op::SLT: token = "<"; break;
    case Op::ULE: case Op::SLE: token = "<="; break;
    case Op::UGT: case Op::SGT: token = ">"; break;
    case Op::UGE: case Op::SGE: token = ">="; break;
    default: return {};
    }
    if (e.op >= Op::Eq && e.op <= Op::SGE) {
        const unsigned width = compare_operand_width(e);
        for (auto &arg : args) {
            // Flip the sign bit so unsigned ordering equals signed ordering.
            if (e.op >= Op::SLT)
                arg = "(" + arg + " ^ " + literal(std::uint64_t{1} << (width - 1)) + ")";
        }
        return "(" + args[0] + " " + token + " " + args[1] + ")";
    }
    return crop("(" + args[0] + " " + token + " " + args[1] + ")", e.width);
}

inline std::string scalar_body(const OperationDecl &op, const std::string &prefix) {
    const EffectSet allowed(Effect::Pure);
    if ((op.effects.bits & ~allowed.bits) || op.results.size() != 1 ||
        scalar_width(op.results[0].type) != op.semantics.width ||
        !is_value_width(op.semantics.width))
        return {};
    std::set<std::string> operands;
    for (const auto &arg : op.operands)
        if (!scalar_width(arg.type) || !operands.insert(arg.name).second) return {};
    std::size_t remaining = 4096;
    return scalar_expr(op.semantics, op, prefix, remaining);
}

} // namespace dynamo::sem::a03::detail

#endif
