#include "../Pipeline.hpp"
#include "Emit.hpp"
#include "ISel.hpp"
#include "Peephole.hpp"
#include "RegAlloc.hpp"

namespace jiterati::be::wasm {

BackendPipeline machine_pipeline() {
    BackendPipeline pipeline;
    pipeline.select_instructions = select_instructions;
    pipeline.allocate_registers = allocate_registers;
    pipeline.finalize_instructions = [](MachineFunction& function) { peephole(function); };
    pipeline.emit_assembly = [](MachineModule const& module) {
        return emit_module(module.functions);
    };
    return pipeline;
}

} // namespace jiterati::be::wasm

namespace jiterati::ir {
std::unique_ptr<ICompiler> create_wasm_ir_compiler() { return create_ir_compiler("wasm"); }
} // namespace jiterati::ir
