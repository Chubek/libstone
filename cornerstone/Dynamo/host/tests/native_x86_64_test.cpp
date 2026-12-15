#include <dynamo/ldynamo.hpp>
#include <dynamo/native_x86_64.hpp>

#include <objchain/inspect_elf.h>

#include <cstddef>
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
    ObjChainElf64 image;
    ObjChainError error;
    const auto opened = objchain_elf64_open(&image, bytes.data(), bytes.size(), &error);
    check(opened == 0, error.message);
    const bool relocatable = image.header.e_type == ET_REL;
    bool tested_code = false, tested_edge = false, tested_relocation = false;
    std::optional<std::uint32_t> other;
    std::size_t symbol_table = 0;
    for (std::size_t i = 1; i < image.header.e_shnum; ++i) {
        Elf64_Shdr table;
        check(objchain_elf64_section(&image, i, &table) == 0, "missing section");
        if (table.sh_type == SHT_SYMTAB) {
            symbol_table = i;
            break;
        }
    }
    check(symbol_table != 0, "missing symbol table");
    Elf64_Shdr table;
    check(objchain_elf64_section(&image, symbol_table, &table) == 0, "missing symbol table");
    for (std::size_t i = 0; i < table.sh_size / sizeof(Elf64_Sym); ++i) {
        Elf64_Sym s;
        const char *raw_name;
        check(objchain_elf64_symbol(&image, symbol_table, i, &s, &raw_name) == 0, "invalid symbol");
        const std::string_view name = raw_name;
        if (name == "dynamo_entry__dynamo_other") other = i;
        if (name != "dynamo_entry" && name != "dynamo_entry__dynamo_helper") continue;
        Elf64_Shdr section;
        check(objchain_elf64_section(&image, s.st_shndx, &section) == 0, "missing function section");
        const auto begin = section.sh_offset + s.st_value - (relocatable ? 0 : section.sh_addr);
        if (name == "dynamo_entry__dynamo_helper") {
            auto corrupt = bytes;
            // Locate the literal encoding without depending on prologue size.
            for (auto i = begin; i + 2 < begin + s.st_size; ++i) {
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
            for (auto i = begin; i + 6 < begin + s.st_size; ++i) {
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
    auto other_machine = bytes;
    other_machine[offsetof(Elf64_Ehdr, e_machine)] = EM_AARCH64;
    ObjChainElf64 other_image;
    check(objchain_elf64_open(&other_image, other_machine.data(), other_machine.size(), &error) == 0,
          "inspection rejected supported ELF machine");
    check(!native::lift_elf(model, other_machine, "dynamo_entry").program,
          "non-AMD64 ELF lifted in the AMD64 profile");
    if (!relocatable) {
        auto shared = bytes;
        shared[offsetof(Elf64_Ehdr, e_type)] = ET_DYN;
        ObjChainElf64 shared_image;
        check(objchain_elf64_open(&shared_image, shared.data(), shared.size(), &error) == 0,
              "inspection rejected ET_DYN");
        check(!native::lift_elf(model, shared, "dynamo_entry").program,
              "ET_DYN lifted in the ET_REL/ET_EXEC profile");
        for (std::size_t i = 0; i < image.header.e_phnum; ++i) {
            Elf64_Phdr segment;
            check(objchain_elf64_segment(&image, i, &segment) == 0, "missing segment");
            if (segment.p_type != PT_LOAD || !(segment.p_flags & PF_X)) continue;
            auto corrupt = bytes;
            const auto flags = image.header.e_phoff + i * sizeof(Elf64_Phdr) + offsetof(Elf64_Phdr, p_flags);
            corrupt[flags] |= PF_W;
            check(!native::lift_elf(model, corrupt, "dynamo_entry").program, "writable text mapping lifted");
            return;
        }
        throw std::runtime_error("missing executable load segment");
    }
    check(other.has_value(), "missing second callee symbol");
    for (std::size_t i = 1; i < image.header.e_shnum; ++i) {
        const char *name;
        check(objchain_elf64_section_name(&image, i, &name) == 0, "missing section name");
        if (std::string_view(name) != ".rela.text.dynamo_entry") continue;
        Elf64_Shdr section;
        check(objchain_elf64_section(&image, i, &section) == 0 &&
              section.sh_type == SHT_RELA && section.sh_link == symbol_table &&
              section.sh_size == sizeof(Elf64_Rela), "expected exactly one call relocation");
        auto corrupt = bytes;
        corrupt[section.sh_offset + offsetof(Elf64_Rela, r_addend)] ^= 1;
        check(!native::lift_elf(model, corrupt, "dynamo_entry").program, "bad call addend lifted");
        corrupt = bytes;
        // Redirect the relocation to an equally valued but different callee.
        // Return-value comparison alone would accept this.
        for (unsigned i = 0; i < 4; ++i)
            corrupt[section.sh_offset + offsetof(Elf64_Rela, r_info) + 4 + i] =
                static_cast<std::uint8_t>(*other >> (8 * i));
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
