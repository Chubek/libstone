#pragma once
#include "OverflowCheck.hpp"
#include "../libir/ControlFlowGraph.hpp"
#include "../libir/CPSGraph.hpp"
#include "../libir/Typed3AC.hpp"
#include <cmath>

namespace firestone::sema {

struct LiteralPolicy {
    bool allow_nonfinite = false;
    bool require_exact_float32 = false;
    bool allow_wide_integer = true;
};

// Operand stores signed int64 or double, so wider source literals must be
// checked before lowering. This checks only the represented literal.
inline ir::Diagnostics check_literal(const ir::Operand& o, LiteralPolicy policy = {}) {
    ir::Diagnostics out;
    if (o.kind == ir::OperandKind::Integer) {
        if (o.type.kind != ir::TypeKind::Integer || !o.type.bits)
            ir::diagnose(out, "literal.integer_type", "integer literal requires positive integer width");
        else if (o.type == ir::Type::boolean()) {
            if (o.integer != 0 && o.integer != 1) ir::diagnose(out, "literal.boolean", "boolean must be zero or one");
        } else if (o.type.bits > 64) {
            if (!policy.allow_wide_integer) ir::diagnose(out, "literal.integer_width", "wide integer literal is not allowed");
        } else if (!SignedRange(o.type.bits).contains(o.integer))
            ir::diagnose(out, "literal.integer_range", "integer literal exceeds signed width");
    } else if (o.kind == ir::OperandKind::Float) {
        if (o.type.kind != ir::TypeKind::Float || (o.type.bits != 32 && o.type.bits != 64)) {
            ir::diagnose(out, "literal.float_type", "float literal requires binary32 or binary64");
        } else if (!std::isfinite(o.floating)) {
            if (!policy.allow_nonfinite) ir::diagnose(out, "literal.nonfinite", "nonfinite floating literal is forbidden");
        } else if (o.type.bits == 32) {
            if (std::abs(o.floating) > std::numeric_limits<float>::max())
                ir::diagnose(out, "literal.float_range", "literal exceeds binary32 range");
            else if (policy.require_exact_float32 && static_cast<double>(static_cast<float>(o.floating)) != o.floating)
                ir::diagnose(out, "literal.float_precision", "literal requires rounding to binary32");
        }
    }
    return out;
}

inline ir::Diagnostics check_literals(const ir::Instruction& instruction, LiteralPolicy policy = {}) {
    ir::Diagnostics out;
    for (const auto& operand : instruction.operands)
        ir::append_diagnostics(out, check_literal(operand, policy), ir::invalid_id, ir::invalid_id);
    return out;
}

inline ir::Diagnostics check_literals(const ir::ControlFlowGraph& cfg, LiteralPolicy policy = {}) {
    ir::Diagnostics out;
    for (auto b : cfg.blocks()) {
        const auto& instructions = cfg.block(b).instructions;
        for (std::size_t n = 0; n < instructions.size(); ++n)
            ir::append_diagnostics(out, check_literals(instructions[n], policy), b, n);
    }
    return out;
}

inline ir::Diagnostics check_literals(const ir::Typed3AC& program, LiteralPolicy policy = {}) {
    ir::Diagnostics out;
    const auto& instructions = program.instructions();
    for (std::size_t n = 0; n < instructions.size(); ++n)
        ir::append_diagnostics(out, check_literals(instructions[n], policy), ir::invalid_id, n);
    return out;
}

inline ir::Diagnostics check_literals(const ir::CPSGraph& program, LiteralPolicy policy = {}) {
    ir::Diagnostics out;
    for (auto node : program.graph().nodes()) {
        const auto& continuation = program.continuation(node);
        for (std::size_t n = 0; n < continuation.bindings.size(); ++n)
            ir::append_diagnostics(out, check_literals(continuation.bindings[n], policy), node, n);
        if (!continuation.tail) continue;
        const auto& tail = *continuation.tail;
        if (tail.value)
            ir::append_diagnostics(out, check_literal(*tail.value, policy), node, ir::invalid_id);
        for (const auto& arguments : tail.arguments)
            for (const auto& argument : arguments)
                ir::append_diagnostics(out, check_literal(argument, policy), node, ir::invalid_id);
    }
    return out;
}

} // namespace firestone::sema
