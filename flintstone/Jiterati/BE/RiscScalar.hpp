#pragma once

#include "Jiterati-MachineIR.hpp"

namespace jiterati::be::risc {

enum class ISA { AArch64, RV64 };

// Both ABIs use eight integer argument registers and a 16-byte aligned stack.
// Use disjoint frame slots for SSA values and phi copies across CFG edges.
void allocate(MachineFunction& function);
std::string emit(MachineFunction const& function, ISA isa);

} // namespace jiterati::be::risc
