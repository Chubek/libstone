#include "../Pipeline.hpp"
#include "Emit.hpp"
#include "ISel.hpp"
#include "Peephole.hpp"
#include "RegAlloc.hpp"

#include <sstream>

namespace jiterati::be::aarch64 {

BackendPipeline machine_pipeline() {
    BackendPipeline pipeline;
    pipeline.select_instructions = select_instructions;
    pipeline.allocate_registers = allocate_registers;
    pipeline.finalize_instructions = [](MachineFunction& function) { peephole(function); };
    pipeline.emit_assembly = [](MachineModule const& module) {
        std::ostringstream text;
        for (auto const& function : module.functions) text << emit_assembly(function) << '\n';
        return text.str();
    };
    return pipeline;
}

} // namespace jiterati::be::aarch64

namespace jiterati::ir {
std::unique_ptr<ICompiler> create_aarch64_ir_compiler() { return create_ir_compiler("aarch64"); }
} // namespace jiterati::ir
