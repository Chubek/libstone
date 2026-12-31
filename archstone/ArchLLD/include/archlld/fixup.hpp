#pragma once
#include <cstdint>
#include <string>
namespace archlld::loader {
// Checked mathematical relocation S+A[-P] bound to a concrete guest field.
// These records concern the actual bytes after a supported fixup, not
// equivalence of guest machine code or an ABI implementation.
struct Fixup {
    std::uint64_t address=0,symbol=0;
    std::int64_t addend=0;
    unsigned bits=0;
    std::uint64_t encoded=0;
    bool pc_relative=false,is_signed=false;
    std::string kind;
};
}
