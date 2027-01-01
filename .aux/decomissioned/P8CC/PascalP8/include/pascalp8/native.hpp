#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace pascalp8 {

// Verify canonical P8BC bytes and compile the supported scalar profile to
// AMD64/SysVAMD64 ELF GAS. Throws on invalid input, unsupported features or
// ArchML diagnostics; no partial artifact is returned.
std::string compile_native(std::span<const std::uint8_t> p8);

} // namespace pascalp8
