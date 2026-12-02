#pragma once

#include <dynamo/register_vm.hpp>

#include <span>

namespace dynamo {

// DRVM v1: 16-byte header, up to 4096 fixed 24-byte records.
// See docs/13-register-bytecode.md for the versioned wire contract.
inline constexpr std::size_t max_register_vm_bytecode_bytes = 16 + 4096 * 24;

// Decode canonical bytes using explicit, unambiguous project semantic bindings.
// Throws std::invalid_argument on malformed/unsupported input or model.
// The returned program still requires check_register_vm_program (or lifting).
RegisterVmProgram decode_register_vm_bytecode(const Model &model,
                                             std::span<const std::uint8_t> bytes);

} // namespace dynamo
