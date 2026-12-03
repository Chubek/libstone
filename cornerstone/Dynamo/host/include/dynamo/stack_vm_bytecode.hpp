#ifndef DYNAMO_STACK_VM_BYTECODE_HPP
#define DYNAMO_STACK_VM_BYTECODE_HPP

#include <dynamo/stack_vm.hpp>

#include <cstddef>
#include <cstdint>
#include <span>

namespace dynamo {

class Model;

// DSVM v1: a 16-byte header followed by exactly count 12-byte records.
inline constexpr std::size_t max_stack_vm_bytecode_bytes = 16 + 4096 * 12;

// Throws std::invalid_argument on malformed bytes or missing/ambiguous
// project semantic bindings. Decoding does not verify stack heights.
StackVmProgram decode_stack_vm_bytecode(const Model &model, std::span<const std::uint8_t> bytes);

} // namespace dynamo

#endif
