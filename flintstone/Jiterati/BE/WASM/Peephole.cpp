#include "Peephole.hpp"

namespace jiterati::be::wasm {

bool peephole(WasmFunction& function) {
    bool changed = false;
    for (auto& block : function.blocks) {
        for (auto& inst : block.instructions) {
            // local.set $x $x is a no-op store.
            if (inst.opcode == "local.set" && inst.operands.size() == 2 &&
                inst.operands[0].key() == inst.operands[1].key()) {
                inst.opcode = "nop";
                inst.operands.clear();
                changed = true;
                continue;
            }
            // i64.or / i64.and of a value with itself is an identity -> local copy.
            if ((inst.operation == Opcode::Or || inst.operation == Opcode::And) &&
                inst.operands.size() == 3 && !inst.operands[1].text.empty() &&
                inst.operands[1].text == inst.operands[2].text) {
                inst.opcode = "local.set";
                inst.operands = { inst.operands[0], inst.operands[1] };
                changed = true;
            }
        }
    }
    return changed;
}

} // namespace jiterati::be::wasm
