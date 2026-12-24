/** @file src/Native.cpp
 *  @brief Process-level native facilities: system assembler, runner, ELF reader.
 */
#include "Jiterati-Native.hpp"
#include "TemporaryDirectory.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace jiterati::native {
namespace {

namespace fs = std::filesystem;

std::string read_bytes(std::string const& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) return {};
    std::ostringstream out;
    out << input.rdbuf();
    return out.str();
}

void write_bytes(std::string const& path, std::string const& data) {
    fs::path file(path);
    if (file.has_parent_path()) fs::create_directories(file.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(data.data(), static_cast<std::streamsize>(data.size()));
    output.close();
    if (!output) throw std::runtime_error("native: cannot write " + path);
}

std::string shell_quote(std::string const& text) {
    std::string out = "'";
    for (char c : text) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    return out + "'";
}

} // namespace

bool have_system_toolchain() {
#if defined(_WIN32)
    return std::system("where cc >NUL 2>&1") == 0;
#else
    return std::system("command -v cc >/dev/null 2>&1") == 0;
#endif
}

static AssembleReport assemble_text(std::string_view target, std::string_view assembly, bool require_object) {
    AssembleReport report;
    // Keystone produces raw instruction bytes, not a relocatable object.
    if (!require_object && asmlink::have_keystone()) {
        asmlink::AssembleResult ks = asmlink::assemble(target, assembly);
        report.ok = ks.ok;
        report.object_bytes = std::move(ks.bytes);
        report.log = ks.error;
        return report;
    }
    std::string triple;
    if (target == "amd64") triple = "x86_64-linux-gnu";
    if (target == "aarch64") triple = "aarch64-linux-gnu";
    if (target == "rv64") triple = "riscv64-linux-gnu";

    std::string driver;
#if defined(__linux__)
    if (!triple.empty() && target == host_target() && have_system_toolchain()) driver = "cc";
#endif
#if !defined(_WIN32)
    if (!triple.empty() && driver.empty() && std::system("command -v clang >/dev/null 2>&1") == 0) {
        driver = "clang --target=" + triple;
        if (target == "rv64") driver += " -march=rv64gc -mabi=lp64d";
    }
#endif
    if (!driver.empty()) {
        detail::TemporaryDirectory work("jiterati-asm");
        std::string stem = (work.path() / "program").string();
        write_bytes(stem + ".s", to_gas(assembly, target));
        std::string log_path = stem + ".log";
        std::string command = driver + " -c -o " + shell_quote(stem + ".o") + " " +
                              shell_quote(stem + ".s") + " >" + shell_quote(log_path) +
                              " 2>&1";
        int rc = std::system(command.c_str());
        report.log = read_bytes(log_path);
        if (rc == 0) {
            std::string object = read_bytes(stem + ".o");
            if (!object.empty() &&
                object.size() > 4 && object[0] == '\x7f' && object[1] == 'E') {
                report.ok = true;
                report.object_bytes.assign(object.begin(), object.end());
                if (require_object && !report.is_relocatable_object()) {
                    report.ok = false;
                    report.log += "\nassembler output is not an ELF relocatable object";
                }
            } else {
                report.log += "\nassembler produced no ELF object";
            }
        } else {
            report.log = driver + " -c failed (exit " + std::to_string(rc) + "):\n" + report.log;
        }
        return report;
    }
    report.log = "no compatible ELF assembler for " + std::string(target) +
                 " (use a native cc or Clang with cross-target support)";
    return report;
}

AssembleReport assemble_text(std::string_view target, std::string_view assembly) {
    return assemble_text(target, assembly, false);
}

AssembleReport assemble_object(std::string_view target, std::string_view assembly) {
    return assemble_text(target, assembly, true);
}

std::vector<std::uint8_t> link_executable(std::string_view target,
                                          std::vector<std::uint8_t> const& object_or_text,
                                          bool object_is_elf) {
    std::vector<std::uint8_t> text = object_or_text;
    if (object_is_elf) {
        auto section = extract_text_section(object_or_text);
        if (!section.empty()) text = std::move(section);
    }
    return asmlink::link_elf(target, text);
}

std::vector<std::uint8_t> link_amd64_program(std::string_view assembly) {
#if defined(__linux__) && defined(__x86_64__)
    std::istringstream lines{std::string(assembly)};
    std::string line;
    std::string entry;
    while (std::getline(lines, line)) {
        if (line.rfind("global ", 0) == 0) {
            entry = line.substr(7);
            break;
        }
    }
    if (entry.empty() || entry.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.$") != std::string::npos ||
        entry == "_start")
        throw std::runtime_error("native: AMD64 program needs an exported function as its entry point");
    if (!have_system_toolchain()) throw std::runtime_error("native: AMD64 program linking requires cc");

    detail::TemporaryDirectory scratch("jiterati-link");
    auto source = (scratch.path() / "program.s").string();
    auto output = (scratch.path() / "program").string();
    auto log = (scratch.path() / "link.log").string();
    std::string program = to_gas(assembly, "amd64");
    program += "\n.globl _start\n_start:\n"
               "  and rsp, -16\n"
               "  xor edi, edi\n  xor esi, esi\n  xor edx, edx\n"
               "  xor ecx, ecx\n  xor r8d, r8d\n  xor r9d, r9d\n"
               "  call " + entry + "\n"
               "  mov edi, eax\n  mov eax, 60\n  syscall\n"
               ".section .note.GNU-stack,\"\",@progbits\n";
    write_bytes(source, program);
    std::string command = "cc -nostdlib -no-pie -Wl,-e,_start -o " + shell_quote(output) +
                          " " + shell_quote(source) + " >" + shell_quote(log) + " 2>&1";
    if (std::system(command.c_str()) != 0)
        throw std::runtime_error("native: AMD64 program linking failed:\n" + read_bytes(log));
    std::string bytes = read_bytes(output);
    if (bytes.empty()) throw std::runtime_error("native: linker produced no AMD64 program");
    return {bytes.begin(), bytes.end()};
#else
    (void)assembly;
    throw std::runtime_error("native: AMD64 program linking requires an AMD64 Linux host");
#endif
}

RunReport run_file(std::string const& path, std::vector<std::string> const& args) {
    RunReport report;
#if defined(_WIN32)
    std::string command = shell_quote(path);
    for (auto const& arg : args) command += " " + shell_quote(arg);
    command += " >NUL 2>&1";
    report.exit_code = std::system(command.c_str());
#else
    detail::TemporaryDirectory work("jiterati-run");
    std::string out_path = (work.path() / "output.log").string();
    std::string command = shell_quote(path);
    for (auto const& arg : args) command += " " + shell_quote(arg);
    command += " >" + shell_quote(out_path) + " 2>&1";
    int rc = std::system(command.c_str());
    if (WIFEXITED(rc)) report.exit_code = WEXITSTATUS(rc);
    else report.exit_code = 128;
    report.output = read_bytes(out_path);
#endif
    return report;
}

void write_file(std::string const& path, std::vector<std::uint8_t> const& bytes,
                bool executable) {
    fs::path file(path);
    if (file.has_parent_path()) fs::create_directories(file.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) throw std::runtime_error("native: cannot write " + path);
    output.write(reinterpret_cast<char const*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    output.close();
#if !defined(_WIN32)
    if (executable) {
        ::chmod(path.c_str(), 0755);
    }
#endif
}

std::vector<std::uint8_t> extract_text_section(std::vector<std::uint8_t> const& elf) {
    std::vector<std::uint8_t> empty;
    if (elf.size() < 64 || elf[0] != 0x7f || elf[1] != 'E' || elf[2] != 'L' ||
        elf[3] != 'F' || elf[4] != 2)
        return empty; // ELF64 only.
    auto u16 = [&](std::size_t off) -> std::uint16_t {
        if (off + 2 > elf.size()) return 0;
        return static_cast<std::uint16_t>(elf[off] | (elf[off + 1] << 8));
    };
    auto u32 = [&](std::size_t off) -> std::uint32_t {
        if (off + 4 > elf.size()) return 0;
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(elf[off + i]) << (8 * i);
        return v;
    };
    auto u64 = [&](std::size_t off) -> std::uint64_t {
        if (off + 8 > elf.size()) return 0;
        std::uint64_t v = 0;
        for (int i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(elf[off + i]) << (8 * i);
        return v;
    };
    std::uint64_t shoff = u64(40);
    std::uint16_t shentsize = u16(58);
    std::uint16_t shnum = u16(60);
    std::uint16_t shstrndx = u16(62);
    if (shoff == 0 || shentsize < 64 || shnum == 0 || shnum > 256) return empty;
    std::uint64_t strtab = shoff + static_cast<std::uint64_t>(shstrndx) * shentsize;
    std::uint64_t str_off = u64(strtab + 24);
    std::uint64_t str_size = u64(strtab + 32);
    auto name = [&](std::uint32_t off) -> std::string {
        std::string out;
        while (off < str_size && str_off + off < elf.size() && elf[str_off + off] != 0) {
            out += static_cast<char>(elf[str_off + off]);
            ++off;
        }
        return out;
    };
    for (std::uint16_t i = 0; i < shnum; ++i) {
        std::uint64_t entry = shoff + static_cast<std::uint64_t>(i) * shentsize;
        if (name(u32(entry)) == ".text") {
            std::uint64_t off = u64(entry + 24);
            std::uint64_t size = u64(entry + 32);
            if (size == 0 || off + size > elf.size() || size > (1u << 26)) return empty;
            return std::vector<std::uint8_t>(elf.begin() + off, elf.begin() + off + size);
        }
    }
    return empty;
}

} // namespace jiterati::native
