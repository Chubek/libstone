#include "RegAlloc.hpp"
#include "BE/RiscScalar.hpp"

namespace jiterati::be::aarch64 {

void allocate_registers(MachineFunction& function) {
    risc::allocate(function);
}

} // namespace jiterati::be::aarch64
