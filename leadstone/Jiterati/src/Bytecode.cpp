/** @file src/Bytecode.cpp
 *  @brief `.jbc` file IO: save/load over the vendored zstd helper.
 */
#include "Jiterati-Bytecode.hpp"
#include "Jiterati-Native.hpp"
#include "TemporaryDirectory.hpp"
#include "zstd/zstd.hpp"

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace jiterati::bytecode {
namespace {

namespace fs = std::filesystem;

std::string read_file(std::string const& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("bytecode: cannot read " + path);
    std::ostringstream out;
    out << input.rdbuf();
    return out.str();
}

void write_file(std::string const& path, std::string const& data) {
    fs::path file(path);
    if (file.has_parent_path()) fs::create_directories(file.parent_path());
    std::ofstream output(path, std::ios::binary);
    if (!output) throw std::runtime_error("bytecode: cannot write " + path);
    output.write(data.data(), static_cast<std::streamsize>(data.size()));
    output.close();
    if (!output) throw std::runtime_error("bytecode: write failed for " + path);
}

std::string json_field(std::string const& json, std::string const& key) {
    std::string needle = "\"" + key + "\":\"";
    auto pos = json.find(needle);
    if (pos == std::string::npos) return {};
    pos += needle.size();
    auto end = json.find('"', pos);
    return end == std::string::npos ? std::string{} : json.substr(pos, end - pos);
}

struct Signature {
    Type result;
    std::vector<Type> parameters;
};

Type abi_type(std::string_view text) {
    auto first = text.find_first_not_of(" \t");
    if (first == std::string_view::npos) throw std::runtime_error("bytecode: missing ABI type");
    text.remove_prefix(first);
    auto token = text.substr(0, text.find_first_of(" \t\r\n="));
    if (token == "i32") return Type::i32();
    if (token == "i64") return Type::i64();
    throw std::runtime_error("bytecode: execution supports only i32 and i64 ABI types");
}

Signature executable_signature(std::string_view ir, std::size_t arity) {
    if (ir.rfind("fn ", 0) != 0 && ir.rfind("func ", 0) != 0) {
        // Raw records without a recognized IR signature predate typed execution.
        if (arity != 0 && arity != 2) throw std::runtime_error("bytecode: untyped entries support 0 or 2 i32 args");
        return {Type::i32(), std::vector<Type>(arity, Type::i32())};
    }

    bool terse = ir.rfind("fn ", 0) == 0;
    auto begin = ir.find('(');
    auto end = ir.find(')');
    if (begin == std::string_view::npos || end == std::string_view::npos || end < begin) {
        throw std::runtime_error("bytecode: malformed executable signature");
    }
    auto arrow = ir.find("->", end);
    if (terse && arrow == std::string_view::npos) throw std::runtime_error("bytecode: missing result type");
    Signature signature{abi_type(terse ? ir.substr(arrow + 2) : ir.substr(5)), {}};
    auto parameters = ir.substr(begin + 1, end - begin - 1);
    while (parameters.find_first_not_of(" \t") != std::string_view::npos) {
        auto comma = parameters.find(',');
        auto parameter = parameters.substr(0, comma);
        auto colon = parameter.find(':');
        if (terse && colon == std::string_view::npos) throw std::runtime_error("bytecode: missing parameter type");
        signature.parameters.push_back(abi_type(terse ? parameter.substr(colon + 1) : parameter));
        if (comma == std::string_view::npos) break;
        parameters.remove_prefix(comma + 1);
    }
    if (signature.parameters.size() != arity) throw std::runtime_error("bytecode: entry argument count mismatch");
    return signature;
}

#if defined(_WIN32)
constexpr std::size_t native_argument_limit = 4;
#else
constexpr std::size_t native_argument_limit = 6;
#endif

template <typename Result, typename... Args>
std::int64_t invoke(void* entry, Signature const& signature,
                    std::vector<std::int64_t> const& arguments, Args... values) {
    constexpr auto count = sizeof...(Args);
    if (count == arguments.size()) {
        return reinterpret_cast<Result (*)(Args...)>(entry)(values...);
    }
    if constexpr (count < native_argument_limit) {
        auto value = arguments[count];
        if (signature.parameters[count] == Type::i32()) {
            return invoke<Result>(entry, signature, arguments, values..., static_cast<std::int32_t>(value));
        }
        return invoke<Result>(entry, signature, arguments, values..., value);
    }
    throw std::runtime_error("bytecode: too many native arguments");
}

} // namespace

void save(BytecodeModule const& image, std::string const& path) {
    std::string header = image.header_json();
    std::string payload = encode_records(image.functions);
    std::string raw = header + "\n" + payload;
    if (third_party::zstd::available()) {
        detail::TemporaryDirectory work("jiterati-jbc-write");
        fs::path tmp = work.path() / "image";
        fs::path tmp_z = work.path() / "image.zst";
        write_file(tmp.string(), raw);
        third_party::zstd::compress(tmp, tmp_z);
        std::string compressed = read_file(tmp_z.string());
        write_file(path, std::string(kMagic) + compressed);
    } else {
        write_file(path, std::string(kMagic) + raw);
    }
}

BytecodeModule load(std::string const& path) {
    std::string blob = read_file(path);
    // Transparent bundle support: skip the shell runtime stub.
    std::string marker(kBundleMarker);
    auto mark = blob.find(marker);
    if (mark != std::string::npos) blob = blob.substr(mark + marker.size());
    if (blob.rfind(kMagic, 0) != 0)
        throw std::runtime_error("bytecode: bad magic in " + path);
    std::string body = blob.substr(sizeof(kMagic) - 1);
    if (third_party::zstd::available()) {
        try {
            detail::TemporaryDirectory work("jiterati-jbc-read");
            fs::path tmp_z = work.path() / "image.zst";
            fs::path tmp = work.path() / "image";
            write_file(tmp_z.string(), body);
            third_party::zstd::decompress(tmp_z, tmp);
            body = read_file(tmp.string());
        } catch (...) {
            // Fall back to treating the body as raw records.
        }
    }
    auto newline = body.find('\n');
    if (newline == std::string::npos)
        throw std::runtime_error("bytecode: missing header in " + path);
    BytecodeModule image;
    std::string header = body.substr(0, newline);
    image.producer = json_field(header, "producer");
    image.version = json_field(header, "version");
    image.target = json_field(header, "target");
    image.entry = json_field(header, "entry");
    image.functions = decode_records(body.substr(newline + 1));
    return image;
}

std::string describe(BytecodeModule const& image) {
    std::ostringstream out;
    out << "bytecode " << image.producer << " " << image.version
        << " target=" << image.target << " entry=" << image.entry
        << " functions=" << image.functions.size() << "\n";
    for (auto const& fn : image.functions)
        out << "  " << fn.name << " ir_bytes=" << fn.ir_text.size()
            << " code_bytes=" << fn.code.size() << "\n";
    return out.str();
}

void bundle_file(std::string const& jbc_path, std::string const& out_path) {
    std::string payload = read_file(jbc_path);
    std::string marker(kBundleMarker);
    auto mark = payload.find(marker);
    std::string image_bytes =
        mark == std::string::npos ? payload : payload.substr(mark + marker.size());
    // Re-load to recover entry/target for the stub header.
    BytecodeModule image = load(jbc_path);
    std::string stub = "#!/bin/sh\n# jiterati bundle entry=" + image.entry +
                       " target=" + image.target + "\n"
                        "# runtime stub: executes via `jiterati-cli run \"$0\" --exec`\n"
                       "if command -v jiterati-cli >/dev/null 2>&1; then\n"
                        "  exec jiterati-cli run \"$0\" --exec \"$@\"\n"
                       "else\n"
                        "  exec Jiterati-CLI run \"$0\" --exec \"$@\"\n"
                       "fi\n";
    write_file(out_path, stub + marker.substr(1) + image_bytes);
#if !defined(_WIN32)
    ::chmod(out_path.c_str(), 0755);
#endif
}

void bundle(BytecodeModule const& image, std::string const& path) {
    detail::TemporaryDirectory work("jiterati-bundle");
    fs::path tmp = work.path() / "image.jbc";
    save(image, tmp.string());
    bundle_file(tmp.string(), path);
}

bool is_bundle(std::string const& path) {
    std::string blob = read_file(path);
    if (blob.rfind("#!", 0) == 0) return true;
    return blob.find(kBundleMarker) != std::string::npos;
}

std::int64_t execute(BytecodeModule const& image, std::string const& entry,
                     std::vector<std::int64_t> args) {
    BytecodeFunction const* record = nullptr;
    for (auto const& fn : image.functions) {
        if (fn.name == entry) {
            record = &fn;
            break;
        }
    }
    if (!record) throw std::runtime_error("bytecode: unknown entry " + entry);
    if (record->code.empty())
        throw std::runtime_error("bytecode: entry '" + entry +
                                 "' carries no executable payload");
    auto target = record->target.empty() ? image.target : record->target;
    if (!target.empty() && target != native::host_target()) {
        throw std::runtime_error("bytecode: executable target " + target + " does not match the host");
    }
    if (args.size() > native_argument_limit) throw std::runtime_error("bytecode: too many native arguments");
    auto signature = executable_signature(record->ir_text, args.size());
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (signature.parameters[i] == Type::i32() && (args[i] < INT32_MIN || args[i] > INT32_MAX)) {
            throw std::runtime_error("bytecode: argument outside i32 range");
        }
    }
    auto size = record->code.size();
    if (record->entry_offset >= size) throw std::runtime_error("bytecode: invalid native entry offset");
#if defined(_WIN32)
    void* memory = VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE,
                                PAGE_READWRITE);
    if (!memory) throw std::runtime_error("bytecode: VirtualAlloc failed");
    CompiledFunction bytes(memory, size, [](void* base, std::size_t) { VirtualFree(base, 0, MEM_RELEASE); });
    std::memcpy(memory, record->code.data(), size);
    DWORD old_protection = 0;
    if (!VirtualProtect(memory, size, PAGE_EXECUTE_READ, &old_protection) ||
        !FlushInstructionCache(GetCurrentProcess(), memory, size)) {
        throw std::runtime_error("bytecode: cannot finalize executable memory");
    }
#else
    void* memory = mmap(nullptr, size, PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (memory == MAP_FAILED) throw std::runtime_error("bytecode: mmap failed");
    CompiledFunction bytes(memory, size, [](void* base, std::size_t length) { munmap(base, length); });
    std::memcpy(memory, record->code.data(), size);
    if (mprotect(memory, size, PROT_READ | PROT_EXEC) != 0) {
        throw std::runtime_error("bytecode: cannot finalize executable memory");
    }
#if defined(__GNUC__) || defined(__clang__)
    auto* code = static_cast<char*>(memory);
    __builtin___clear_cache(code, code + size);
#endif
#endif
    auto* address = static_cast<std::uint8_t*>(bytes.entry()) + record->entry_offset;
    if (signature.result == Type::i32()) return invoke<std::int32_t>(address, signature, args);
    return invoke<std::int64_t>(address, signature, args);
}

} // namespace jiterati::bytecode
