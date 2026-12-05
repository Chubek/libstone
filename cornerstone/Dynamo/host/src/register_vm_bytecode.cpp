#include <dynamo/ldynamo.hpp>
#include <dynamo/register_vm_bytecode.hpp>

#include "json_integer.hpp"

#include <array>
#include <bit>
#include <stdexcept>

namespace dynamo {
namespace {

namespace code = detail::input_code;
namespace limit = detail::input_limit;

[[noreturn]] void malformed(std::string_view code, std::size_t offset, std::string message) {
    detail::reject_input(code, "register bytecode at byte " + std::to_string(offset) + ": " + message);
}

// Callers establish the complete header/record range before reading fields.
std::uint64_t little(std::span<const std::uint8_t> bytes, std::size_t offset, unsigned width) {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < width; ++i)
        value |= std::uint64_t(bytes[offset + i]) << (8 * i);
    return value;
}

constexpr std::array<std::string_view, 8> semantics{
    "", "i64.const", "i64.add.checked", "i64.sub.checked", "eq", "jump", "branch", "i64.return"
};

} // namespace

RegisterVmProgram decode_register_vm_bytecode(const Model &model,
                                             std::span<const std::uint8_t> bytes) {
    const auto *profile = model.register_vm_profile();
    if (!profile || profile->register_count == 0 || profile->register_count > 1024)
        detail::reject_input(code::invalid_width,
                             "register bytecode requires a register_vm model with 1 through 1024 registers");
    // The byte bound is checked before any header field is read, so an oversized
    // buffer is refused without touching its contents.
    if (bytes.size() > max_register_vm_bytecode_bytes)
        malformed(code::too_large, 0, "file exceeds 98320 bytes");
    if (bytes.size() < 16)
        malformed(code::truncated, bytes.size(), "truncated 16-byte header");
    if (bytes[0] != 'D' || bytes[1] != 'R' || bytes[2] != 'V' || bytes[3] != 'M')
        malformed(code::bad_magic, 0, "expected DRVM magic");
    if (little(bytes, 4, 2) != 1)
        malformed(code::bad_version, 4, "unsupported version (expected 1)");
    if (little(bytes, 6, 2) != 16)
        malformed(code::invalid_width, 6, "expected header size 16");
    if (little(bytes, 12, 2) != 24)
        malformed(code::invalid_width, 12, "expected record size 24");
    if (little(bytes, 14, 2) != 0)
        malformed(code::reserved_field, 14, "reserved header field must be zero");
    const auto count = static_cast<std::size_t>(little(bytes, 8, 4));
    if (count == 0 || count > limit::nodes)
        malformed(code::out_of_range, 8, "instruction count must be 1 through 4096");
    // Exact length: trailing bytes are refused, never ignored.
    if (bytes.size() != 16 + count * 24)
        malformed(count > (bytes.size() - 16) / 24 ? code::truncated : code::trailing_input, 8,
                  "instruction count does not match exact file length");

    RegisterVmProgram program{model.name(), {}};
    program.instructions.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const auto base = 16 + index * 24;
        const auto opcode = bytes[base];
        if (opcode == 0 || opcode >= semantics.size())
            malformed(code::unknown_op, base, "unsupported opcode " + std::to_string(opcode));
        if (bytes[base + 1] != 0)
            malformed(code::reserved_field, base + 1, "reserved record field must be zero");
        RegisterVmOperation inst;
        for (const auto &[name, binding] : profile->semantics) {
            if (binding != semantics[opcode]) continue;
            if (!inst.op.empty())
                malformed(code::duplicate_field, base,
                          "ambiguous semantic binding: " + std::string(binding));
            inst.op = name;
        }
        if (inst.op.empty())
            malformed(code::unknown_op, base, "missing semantic binding: " + std::string(semantics[opcode]));

        const bool constant = opcode == 1;
        const bool binary = opcode >= 2 && opcode <= 4;
        const bool branch = opcode == 6;
        const bool returns = opcode == 7;
        const std::array<bool, 3> used_registers{constant || binary, binary || branch || returns, binary};
        for (std::size_t field = 0; field < used_registers.size(); ++field) {
            const auto offset = base + 2 + field * 2;
            const auto value = static_cast<std::size_t>(little(bytes, offset, 2));
            if (!used_registers[field]) {
                if (value != 0xffff) malformed(code::reserved_field, offset, "unused register field must be 0xffff");
            } else {
                if (value >= profile->register_count)
                    malformed(code::out_of_range, offset, "register outside the model's register count");
                if (field == 0) inst.destination = value;
                else inst.arguments.push_back(value);
            }
        }
        const std::size_t target_count = branch ? 2 : opcode == 5 ? 1 : 0;
        for (std::size_t field = 0; field < 2; ++field) {
            const auto offset = base + 8 + field * 4;
            const auto value = little(bytes, offset, 4);
            if (field >= target_count) {
                if (value != 0xffffffff) malformed(code::reserved_field, offset, "unused target field must be 0xffffffff");
            } else {
                if (value >= count) malformed(code::out_of_range, offset, "target outside the instruction count");
                inst.targets.push_back(static_cast<std::size_t>(value));
            }
        }
        const auto immediate = little(bytes, base + 16, 8);
        if (constant) inst.immediate = std::bit_cast<std::int64_t>(immediate);
        else if (immediate != 0) malformed(code::reserved_field, base + 16, "unused immediate must be zero");
        program.instructions.push_back(std::move(inst));
    }
    return program;
}

} // namespace dynamo
