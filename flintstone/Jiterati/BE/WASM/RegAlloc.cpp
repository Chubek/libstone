#include "RegAlloc.hpp"

namespace jiterati::be::wasm {

// WASM has no registers: every value lives in a local.  Parameters occupy the
// first local slots; each temporary (%t*) encountered gets the next slot.
void allocate_registers(WasmFunction& function) {
    for (auto const& parameter : function.parameters) {
        function.allocations[parameter.key()] = {
            MachineLocation::Kind::Local, "$p" + std::to_string(parameter.index), 0, parameter.type};
    }
    for (auto& block : function.blocks) {
        for (auto& inst : block.instructions) {
            for (auto const& op : inst.operands) {
                if (op.kind != MachineOperandKind::VirtualRegister || function.location(op)) continue;
                function.allocations[op.key()] = {
                    MachineLocation::Kind::Local, "$t" + std::to_string(op.index), 0, op.type};
            }
        }
    }
}

} // namespace jiterati::be::wasm
