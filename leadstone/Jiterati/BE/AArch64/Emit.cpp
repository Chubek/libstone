#include "Emit.hpp"
#include "BE/RiscScalar.hpp"

namespace jiterati::be::aarch64 {

std::string emit_assembly(MachineFunction const& function) {
    return risc::emit(function, risc::ISA::AArch64);
}

} // namespace jiterati::be::aarch64
