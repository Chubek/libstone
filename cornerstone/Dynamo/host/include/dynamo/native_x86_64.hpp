#ifndef DYNAMO_NATIVE_X86_64_HPP
#define DYNAMO_NATIVE_X86_64_HPP

#include <dynamo/register_vm.hpp>

#include <span>

namespace dynamo::native_x86_64 {

// Closed target profile, not a processor timing model. All VM registers
// have disjoint frame homes; RAX/RCX are caller-saved scratch, RBP is saved,
// and RSP is aligned at calls. No red zone or callee-saved allocation.
struct LinuxSysV {
    static constexpr std::string_view id = "dynamo.linux-x86-64-sysv-register-vm/v1";
    static constexpr unsigned stack_alignment = 16;
    static constexpr unsigned slot_bytes = 8;
    static constexpr std::size_t step_budget = 100'000;
};

struct Assembly {
    std::string text;
    std::string error;
};

struct Lift {
    std::optional<RegisterVmProgram> program;
    std::string error;
};

struct Validation {
    bool matched = false;
    std::optional<std::int64_t> checked_return;
    std::string error;
};

// Verified, closed zero-argument functions returning int64_t. Accepts
// direct internal calls, branches, and loops. Source must return within
// the VM's limits; this is not a backend for arbitrary callable contracts.
// Assembly is AT&T syntax (assemble with a GNU-compatible assembler).
[[nodiscard]] Assembly emit_assembly(const Model &, const RegisterVmProgram &,
                                      std::string_view entry_symbol);

// Recover VM instructions from exact function bytes in ELF64 LE x86-64
// ET_REL or ET_EXEC. Uses Objchain for sections, symbols and relocations.
[[nodiscard]] Lift lift_elf(const Model &, std::span<const std::uint8_t>,
                           std::string_view entry_symbol);

// Compare all lifted operations, edges and call targets, then compare the
// single closed execution. No arbitrary native code is run by this API.
[[nodiscard]] Validation validate_elf(const Model &, const RegisterVmProgram &,
                                      std::span<const std::uint8_t>,
                                      std::string_view entry_symbol);

} // namespace dynamo::native_x86_64

#endif
