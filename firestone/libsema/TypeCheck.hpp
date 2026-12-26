#pragma once
#include "CallCheck.hpp"
#include "../libir/SimpleSSAGraph.hpp"
#include "../libir/CPSGraph.hpp"
#include "../libir/Typed3AC.hpp"

namespace firestone::sema {

inline ir::Diagnostics check_types(const ir::Instruction& instruction, const std::function<ir::Type(ir::ValueId)>& resolve) {
    auto result = ir::verify_instruction(instruction, [&](ir::ValueId id) {
        return id == ir::invalid_id ? ir::Type{} : resolve(id);
    });
    if (instruction.result == ir::invalid_id)
        ir::diagnose(result, "result", "invalid result register");
    return result;
}
// Checks instruction shape and types. Use check_blocks for CFG structure.
inline ir::Diagnostics check_types(const ir::ControlFlowGraph& cfg, const std::function<ir::Type(ir::ValueId)>& resolve) {
    ir::Diagnostics result;
    for (auto block : cfg.blocks()) {
        const auto& instructions = cfg.block(block).instructions;
        for (std::size_t n = 0; n < instructions.size(); ++n)
            ir::append_diagnostics(result, check_types(instructions[n], resolve), block, n);
    }
    return result;
}
inline ir::Diagnostics check_types(const ir::Typed3AC& program) {
    auto result = program.verify();
    for (ir::ValueId id = 0; id < program.register_count(); ++id)
        if (!program.type(id).valid_value())
            ir::diagnose(result, "type", "register declaration has no valid value type", id);
    return result;
}
inline ir::Diagnostics check_types(const ir::CPSGraph& program) { return program.verify(); }
inline ir::Diagnostics check_types(const ir::SimpleSSAGraph& program) { return program.verify(); }

inline ir::Diagnostics check_types(const ir::Typed3AC& program, const FunctionSignatures& signatures) {
    auto result = check_types(program);
    const auto resolve = [&](ir::ValueId id) { return id < program.register_count() ? program.type(id) : ir::Type{}; };
    const auto& instructions = program.instructions();
    for (std::size_t n = 0; n < instructions.size(); ++n)
        ir::append_diagnostics(result, check_call(instructions[n], signatures, resolve), ir::invalid_id, n);
    return result;
}
inline ir::Diagnostics check_types(const ir::CPSGraph& program, const FunctionSignatures& signatures) {
    auto result = check_types(program);
    const auto resolve = [&](ir::ValueId id) { return id < program.value_count() ? program.type(id) : ir::Type{}; };
    for (auto node : program.graph().nodes()) {
        const auto& bindings = program.continuation(node).bindings;
        for (std::size_t n = 0; n < bindings.size(); ++n)
            ir::append_diagnostics(result, check_call(bindings[n], signatures, resolve), node, n);
    }
    return result;
}
inline ir::Diagnostics check_types(const ir::SimpleSSAGraph& program, const FunctionSignatures& signatures) {
    auto result = check_types(program);
    auto more = check_calls(program.cfg(), signatures, [&](ir::ValueId id) { return id < program.value_count() ? program.type(id) : ir::Type{}; });
    for (auto& diagnostic : more) result.push_back(std::move(diagnostic));
    return result;
}

} // namespace firestone::sema
