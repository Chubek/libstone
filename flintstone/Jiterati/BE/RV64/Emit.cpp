#include "Emit.hpp"
#include "BE/RiscScalar.hpp"

namespace jiterati::be::rv64 {

std::string emit_assembly(MachineFunction const& function) {
    return risc::emit(function, risc::ISA::RV64);
}

} // namespace jiterati::be::rv64
