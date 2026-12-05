#include <dynamo/ldynamo.hpp>
#include <dynamo/stack_vm_bytecode.hpp>

#include "json_integer.hpp"

#include <array>
#include <bit>
#include <stdexcept>
#include <string>

namespace dynamo {
namespace {

namespace code = detail::input_code;
namespace limit = detail::input_limit;

[[noreturn]] void malformed(std::string_view code, std::size_t offset, std::string message) {
    detail::reject_input(code, "stack bytecode at byte " + std::to_string(offset) + ": " + message);
}

// Callers establish the complete header/record range before reading fields.
std::uint64_t little(std::span<const std::uint8_t> bytes, std::size_t offset, unsigned width) {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < width; ++i)
        value |= std::uint64_t(bytes[offset + i]) << (8 * i);
    return value;
}

constexpr std::array<std::string_view, 11> semantics{
    "", "i32.const", "i32.add.checked", "i32.sub.checked", "i32.dup", "i32.swap",
    "i32.pop", "i32.jump", "i32.branchz", "i32.branchnz", "i32.return"
};

} // namespace

StackVmProgram decode_stack_vm_bytecode(const Model &model, std::span<const std::uint8_t> bytes) {
    const auto *profile = model.stack_vm_profile();
    if (!profile)
        detail::reject_input(code::invalid_width, "stack bytecode requires a stack_vm model");
    if (bytes.size() > max_stack_vm_bytecode_bytes)
        malformed(code::too_large, 0, "file exceeds 49168 bytes");
    if (bytes.size() < 16)
        malformed(code::truncated, bytes.size(), "truncated 16-byte header");
    if (bytes[0] != 'D' || bytes[1] != 'S' || bytes[2] != 'V' || bytes[3] != 'M')
        malformed(code::bad_magic, 0, "expected DSVM magic");
    if (little(bytes, 4, 2) != 1)
        malformed(code::bad_version, 4, "unsupported version (expected 1)");
    if (little(bytes, 6, 2) != 16)
        malformed(code::invalid_width, 6, "expected header size 16");
    if (little(bytes, 12, 2) != 12)
        malformed(code::invalid_width, 12, "expected record size 12");
    if (little(bytes, 14, 2) != 0)
        malformed(code::reserved_field, 14, "reserved header field must be zero");
    const auto count = static_cast<std::size_t>(little(bytes, 8, 4));
    if (count == 0 || count > limit::nodes)
        malformed(code::out_of_range, 8, "instruction count must be 1 through 4096");
    if (bytes.size() != 16 + count * 12)
        malformed(count > (bytes.size() - 16) / 12 ? code::truncated : code::trailing_input, 8,
                  "instruction count does not match exact file length");

    StackVmProgram program{model.name(), {}};
    program.instructions.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const auto base = 16 + index * 12;
        const auto opcode = bytes[base];
        if (opcode == 0 || opcode >= semantics.size())
            malformed(code::unknown_op, base, "unsupported opcode " + std::to_string(opcode));
        if (bytes[base + 1] != 0)
            malformed(code::reserved_field, base + 1, "reserved record field must be zero");
        if (little(bytes, base + 6, 2) != 0)
            malformed(code::reserved_field, base + 6, "reserved record field must be zero");

        StackVmOperation operation;
        for (const auto &instruction : profile->instructions) {
            if (!instruction.semantics || *instruction.semantics != semantics[opcode])
                continue;
            if (!operation.op.empty())
                malformed(code::duplicate_field, base,
                          "ambiguous semantic binding: " + std::string(semantics[opcode]));
            operation.op = instruction.name;
        }
        if (operation.op.empty())
            malformed(code::unknown_op, base, "missing semantic binding: " + std::string(semantics[opcode]));

        const bool constant = opcode == 1;
        const bool jump = opcode == 7;
        const bool branch = opcode == 8 || opcode == 9;
        const std::size_t target_count = branch ? 2 : jump ? 1 : 0;
        for (std::size_t field = 0; field < 2; ++field) {
            const auto offset = base + 2 + field * 2;
            const auto value = little(bytes, offset, 2);
            if (field >= target_count) {
                if (value != 0xffff)
                    malformed(code::reserved_field, offset, "unused target field must be 0xffff");
            } else {
                if (value >= count)
                    malformed(code::out_of_range, offset, "target outside the instruction count");
                operation.targets.push_back(static_cast<std::size_t>(value));
            }
        }
        const auto immediate = static_cast<std::uint32_t>(little(bytes, base + 8, 4));
        if (constant)
            operation.immediate = std::bit_cast<std::int32_t>(immediate);
        else if (immediate != 0)
            malformed(code::reserved_field, base + 8, "unused immediate must be zero");
        program.instructions.push_back(std::move(operation));
    }
    return program;
}

} // namespace dynamo
