#pragma once
#include "compute.hpp"

namespace archcompute {
struct C99PortV1 {
    std::string name;
    std::size_t words{};
};

struct C99ModuleV1 {
    std::string header;
    std::vector<C99PortV1> inputs;  // Input nodes in declaration order.
    std::vector<C99PortV1> outputs; // Program output order.
    std::size_t workspace_words{};
};

bool c99_compiler_available() noexcept;

// Generate a self-contained header for the pure u32 ComputeIR vector profile.
// The header's archcompute_u32_c99_run_v1 takes caller-owned buffers; see
// docs/COMPILER.md for the buffer contract. This API only emits source.
C99ModuleV1 compile_c99_v1(const Program&);
} // namespace archcompute
