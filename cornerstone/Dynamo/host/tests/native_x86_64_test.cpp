#include <dynamo/ldynamo.hpp>
#include <dynamo/native_x86_64.hpp>

#include <qELF.hpp>

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {

using namespace dynamo;
namespace native = dynamo::native_x86_64;

std::string read(const char *path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error(std::string("cannot read ") + path);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void check(bool valid, std::string_view message) {
    if (!valid) throw std::runtime_error(std::string(message));
}

RegisterVmProgram fixture() {
    RegisterVmProgram source;
    source.ir = "cellvm";
    auto &ops = source.instructions;
    for (std::size_t i = 0; i < 12; ++i)
        ops.push_back({"const", i, {}, static_cast<std::int64_t>(i + 1), {}, {}, {}});
    ops.push_back({"const", 12, {}, 0, {}, {}, {}});
    ops.push_back({"const", 20, {}, 3, {}, {}, {}});
    ops.push_back({"call", 14, {}, {}, {}, {}, "helper"});
    ops.push_back({"eq", 15, {20, 12}, {}, {}, {}, {}});
    ops.push_back({"branch", {}, {15}, {}, {20, 17}, {}, {}});
    ops.push_back({"add", 14, {14, 20}, {}, {}, {}, {}});
    ops.push_back({"sub", 20, {20, 0}, {}, {}, {}, {}});
    ops.push_back({"jump", {}, {}, {}, {15}, {}, {}});
    for (std::size_t i = 0; i < 12; ++i)
        ops.push_back({"add", 14, {14, i}, {}, {}, {}, {}});
    ops.push_back({"ret", {}, {14}, {}, {}, {}, {}});
    source.functions.push_back({"helper", {
        {"const", 0, {}, -10, {}, {}, {}},
        {"ret", {}, {0}, {}, {}, {}, {}}
    }});
    source.functions.push_back({"other", source.functions.front().instructions});
    return source;
}

void inspect(const Model &model, const RegisterVmProgram &source,
             const std::vector<std::uint8_t> &bytes) {
    const auto validation = native::validate_elf(model, source, bytes, "dynamo_entry");
    check(validation.matched && validation.checked_return == 74, validation.error);
    const auto image = qbfd::elf::ELFFile::open(bytes, {});
    check(bool(image), "qBFD could not open fixture");
    bool tested_code = false, tested_edge = false, tested_relocation = false;
    for (const auto &s : (*image)->symbols()) {
        if (s.name != "dynamo_entry" && s.name != "dynamo_entry__dynamo_helper") continue;
        const auto &section = (*image)->sections().at(*s.section);
        const auto begin = section.fileOffset + s.value - section.vma;
        if (s.name == "dynamo_entry__dynamo_helper") {
            auto corrupt = bytes;
            // Locate the literal encoding without depending on prologue size.
            for (auto i = begin; i + 2 < begin + s.size; ++i) {
                if (bytes[i] != 0x48 || bytes[i + 1] != 0xb8) continue;
                corrupt[i + 2] ^= 1;
                check(native::lift_elf(model, corrupt, "dynamo_entry").program.has_value(),
                      "changing a literal should still lift");
                check(!native::validate_elf(model, source, corrupt, "dynamo_entry").matched,
                      "changed literal passed validation");
                tested_code = true;
                break;
            }
        } else {
            for (auto i = begin; i + 6 < begin + s.size; ++i) {
                if (bytes[i] != 0x0f || bytes[i + 1] != 0x85) continue;
                auto corrupt = bytes;
                ++corrupt[i + 2]; // Branch into the middle of a decoded operation.
                check(!native::lift_elf(model, corrupt, "dynamo_entry").program,
                      "misaligned branch target lifted");
                tested_edge = true;
                break;
            }
        }
    }
    check(tested_code && tested_edge, "missing mutation sites");
    check(!native::lift_elf(model, std::span(bytes).first(63), "dynamo_entry").program,
          "truncated ELF lifted");
    if ((*image)->fileType() != qbfd::FileType::Relocatable) return;
    std::optional<std::uint32_t> other;
    for (const auto &s : (*image)->symbols())
        if (s.name == "dynamo_entry__dynamo_other") other = s.index;
    check(other.has_value(), "missing second callee symbol");
    for (const auto &section : (*image)->sections()) {
        if (section.name != ".rela.text.dynamo_entry") continue;
        check(section.fileSize == 24, "expected exactly one call relocation");
        auto corrupt = bytes;
        corrupt[section.fileOffset + 16] ^= 1; // Change RELA addend, leave code unchanged.
        check(!native::lift_elf(model, corrupt, "dynamo_entry").program, "bad call addend lifted");
        corrupt = bytes;
        // Redirect the relocation to an equally valued but different callee.
        // Return-value comparison alone would accept this.
        for (unsigned i = 0; i < 4; ++i)
            corrupt[section.fileOffset + 12 + i] = static_cast<std::uint8_t>(*other >> (8 * i));
        check(native::lift_elf(model, corrupt, "dynamo_entry").program.has_value(), "alternate call did not lift");
        check(!native::validate_elf(model, source, corrupt, "dynamo_entry").matched,
              "redirected call passed validation");
        tested_relocation = true;
    }
    check(tested_relocation, "object omitted direct call relocation");
}

} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 3 && argc != 4) return 2;
        auto profile = read(argv[1]);
        const auto register_count = profile.find("registers = 8,");
        check(register_count != std::string::npos, "expected eight-register base profile");
        profile.replace(register_count, std::string_view("registers = 8,").size(), "registers = 32,");
        const auto model = build({"cellvm", "register_vm", {argv[1], std::move(profile)}, {}});
        const auto source = fixture();
        if (std::string_view(argv[2]) == "emit" && argc == 3) {
            auto too_shallow = source;
            too_shallow.call_depth = 1;
            check(native::emit_assembly(model, too_shallow, "dynamo_entry").text.empty(),
                  "trapping call depth was emitted");
            auto uses_memory = source;
            uses_memory.memory = {0};
            uses_memory.instructions[0] = {"load", 0, {}, {}, {}, 0, {}};
            const auto refused = native::emit_assembly(model, uses_memory, "dynamo_entry");
            check(refused.text.empty() && refused.error.find("instruction 0") != std::string::npos,
                  "memory refusal lost its instruction offset");
            check(native::emit_assembly(model, source, "bad\nsymbol").text.empty(), "unsafe symbol emitted");
            const auto assembly = native::emit_assembly(model, source, "dynamo_entry");
            check(!assembly.text.empty(), assembly.error);
            std::cout << assembly.text;
        } else if (std::string_view(argv[2]) == "inspect" && argc == 4) {
            const auto data = read(argv[3]);
            inspect(model, source, {data.begin(), data.end()});
        } else return 2;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
