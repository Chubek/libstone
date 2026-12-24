#ifndef JITERATI_BE_AMD64_BACKEND_HPP_INCLUDED
#define JITERATI_BE_AMD64_BACKEND_HPP_INCLUDED

#include "../../include/Jiterati-BE.hpp"

#include <cstddef>
#include <string>

namespace jiterati::be {

/// Concrete AMD64 (System V / x86-64) backend.
///
/// Lowers through MachineIR to x86-64 bytes in executable memory.
/// Text assembly and the JIT use the same encoder.
///
/// Supports scalar integer/pointer parameters in ABI registers, arithmetic,
/// comparisons, conversions, loads/stores, branches and returns. Calls are
/// emitted for assembly and object linking; the in-memory JIT has no resolver.
/// The general allocator uses stack homes across blocks; a single binary
/// operation followed by a return can use ABI registers directly.
class AMD64Backend : public Backend {
public:
    AMD64Backend() = default;

    std::string target_id() const override { return "amd64"; }

    std::unique_ptr<CompiledFunction> compile_function(Function& fn) override;

    std::string emit_assembly(Function& fn) override;

    std::unique_ptr<AssemblerContext> create_assembler_context() override;
    ABI& abi() override;
    RegAllocator& allocator() override;

};

} // namespace jiterati::be

#endif // JITERATI_BE_AMD64_BACKEND_HPP_INCLUDED
