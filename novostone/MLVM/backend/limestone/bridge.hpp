#pragma once

#include <limestone/limestone.hpp>

#include "../../ir/scalar.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace mlvm::backend::limestone {

// One closed, straight-line SSA block. IDs identify instructions and, except
// for ret, their results. Operands name earlier results in the block.
//
// Supported operations: const (signed 64-bit literal), add, sub, mul (i64
// arithmetic modulo 2^64), and a final ret of one i64 value. Set type to "i64"
// on value producers and leave it empty on ret. Only const takes an immediate.
// origin is an optional caller-provided source location for diagnostics.
struct ScalarInstruction {
    uint32_t id = 0;
    std::string opcode;
    std::string type;
    std::vector<uint32_t> operands;
    std::optional<int64_t> immediate;
    std::string origin;
};

// Verify the block and translate it to a target-independent selection graph.
::limestone::Result<::limestone::unisel::Program>
lower_scalar(std::span<const ScalarInstruction> instructions);

::limestone::Result<::limestone::unisel::Program>
lower_block(const ir::scalar::Block& block);

// Lower and run the existing Limestone pipeline against supplied ISA metadata.
// The target must provide selection rules for this scalar contract. By default
// the result is scheduled virtual MachineIR. Allocation and encoding are opt-in
// and use only the register and encoding information supplied by the target.
// TraceML execution tracing is not available for a scalar block.
::limestone::Result<::limestone::Module>
compile_scalar(std::span<const ScalarInstruction> instructions,
                const ::limestone::metacode::Architecture& architecture,
                const ::limestone::PipelineOptions& options = {});

::limestone::Result<::limestone::Module>
compile_block(const ir::scalar::Block& block,
              const ::limestone::metacode::Architecture& architecture,
              const ::limestone::PipelineOptions& options = {});

} // namespace mlvm::backend::limestone
