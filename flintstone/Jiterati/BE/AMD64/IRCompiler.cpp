#include "../Pipeline.hpp"
#include "Emit.hpp"
#include "ISel.hpp"
#include "Peephole.hpp"
#include "RegAlloc.hpp"
#include "Rewrite.hpp"

namespace jiterati::be::amd64 {

BackendPipeline machine_pipeline() {
    BackendPipeline pipeline;
    pipeline.select_instructions = select_instructions;
    pipeline.allocate_registers = allocate_registers;
    pipeline.finalize_instructions = [](MachineFunction& function) {
        rewrite(function);
        peephole(function);
    };
    pipeline.emit_assembly = emit_module;
    pipeline.emit_executable = install_code;
    pipeline.executable_is_position_independent = true;
    return pipeline;
}

} // namespace jiterati::be::amd64

namespace jiterati::ir {
std::unique_ptr<ICompiler> create_amd64_ir_compiler() { return create_ir_compiler("amd64"); }
} // namespace jiterati::ir
