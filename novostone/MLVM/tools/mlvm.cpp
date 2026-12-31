#include "cli_io.hpp"
#include "../interop/extens1bl.hpp"
#include "../runtime/scripting.hpp"

#include "MLVM/ir/ir.h"

#include <charconv>
#include <iostream>
#include <memory>
#include <span>

namespace mlvm_cli {
namespace {
using Value = std::unique_ptr<mlvm_k_value, decltype(&mlvm_k_free)>;
using Module = std::unique_ptr<mlvm_ir_module, decltype(&mlvm_ir_free)>;

constexpr std::size_t max_artifact_bytes = 64 * 1024 * 1024;
constexpr std::size_t max_source_bytes = 1024 * 1024;

void usage(std::ostream &out) {
    out << "Usage:\n"
           "  mlvm compile SOURCE -o ARTIFACT   Compile CCAMR source to serialized semantic IR\n"
           "  mlvm verify ARTIFACT              Verify a CCAMR semantic IR artifact\n"
           "  mlvm run ARTIFACT                 Run verified CCAMR IR and print its first scalar result\n"
           "  mlvm script --languages           List available Extens1bl languages\n"
           "  mlvm script LANGUAGE SOURCE       Evaluate trusted source through Extens1bl\n"
           "\n"
           "Native code emission and package registries are unsupported by this CLI.\n";
}

std::string_view text(const mlvm_k_value *value) {
    return value && value->kind == MLVM_K_STRING && value->as.string ? value->as.string : "";
}

std::string_view field(const mlvm_k_value *record, const char *name) {
    return text(mlvm_k_get(record, name));
}

Value record() {
    Value value(mlvm_k_new(MLVM_K_OBJECT), mlvm_k_free);
    if (!value) {
        throw std::bad_alloc();
    }
    return value;
}

void put(mlvm_k_value *record, const char *name, const std::string &value) {
    if (!mlvm_k_put(record, name, mlvm_k_string(value.c_str()))) {
        throw std::bad_alloc();
    }
}

Value step(const char *operation, const mlvm_ir_module *input = nullptr,
           const mlvm_k_value *payload = nullptr, mlvm_ir_module **output = nullptr) {
    Value result(mlvm_ir_run(operation, input, payload, output), mlvm_k_free);
    if (const auto *diagnostics = mlvm_k_get(result.get(), "diagnostics");
        diagnostics && diagnostics->kind == MLVM_K_ARRAY) {
        for (std::size_t i = 0; i < diagnostics->as.array.len; ++i) {
            const auto *entry = diagnostics->as.array.items[i];
            const auto source = field(entry, "source_name");
            const auto *begin = mlvm_k_get(mlvm_k_get(entry, "span"), "begin");
            const auto *line = mlvm_k_get(begin, "line");
            const auto *column = mlvm_k_get(begin, "column");
            std::cerr << "mlvm: ";
            if (!source.empty()) {
                std::cerr << (source.starts_with('@') ? source.substr(1) : source) << ':';
                if (line && column && line->kind == MLVM_K_INTEGER && column->kind == MLVM_K_INTEGER) {
                    std::cerr << line->as.integer << ':' << column->as.integer << ':';
                }
                std::cerr << ' ';
            }
            std::cerr << field(entry, "severity") << " [" << field(entry, "code")
                      << "]: " << field(entry, "message") << '\n';
        }
    }
    if (field(result.get(), "status") != "ok") {
        throw std::runtime_error(std::string("CCAMR ") + operation + " failed");
    }
    return result;
}

Module module_step(const char *operation, const mlvm_ir_module *input, const mlvm_k_value *payload) {
    mlvm_ir_module *output = nullptr;
    step(operation, input, payload, &output);
    return Module(output, mlvm_ir_free);
}

std::string to_hex(std::string_view bytes) {
    constexpr char digits[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(bytes.size() * 2);
    for (unsigned char byte : bytes) {
        hex += digits[byte >> 4];
        hex += digits[byte & 15];
    }
    return hex;
}

std::string from_hex(std::string_view hex) {
    if (hex.size() % 2 != 0) {
        throw std::runtime_error("invalid hex returned by CCAMR");
    }
    std::string bytes;
    bytes.reserve(hex.size() / 2);
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        unsigned value = 0;
        const char *end = hex.data() + i + 2;
        const auto result = std::from_chars(end - 2, end, value, 16);
        if (result.ec != std::errc{} || result.ptr != end) {
            throw std::runtime_error("invalid hex returned by CCAMR");
        }
        bytes += static_cast<char>(value);
    }
    return bytes;
}

void compile(const fs::path &source, const fs::path &destination) {
    auto payload = record();
    put(payload.get(), "source", read_text(source, max_source_bytes));
    check_distinct(source, destination);
    put(payload.get(), "source_name", "@" + source.string());
    const auto ast = module_step("parse", nullptr, payload.get());
    const auto semantic = module_step("lower", ast.get(), nullptr);
    const auto result = step("serialize", semantic.get());
    const auto *value = mlvm_k_get(result.get(), "value");
    if (field(value, "format") != "ccamr-ir" || field(value, "encoding") != "hex" ||
        field(value, "bytes").empty()) {
        throw std::runtime_error("CCAMR returned no serialized semantic IR");
    }
    write_output(destination, from_hex(field(value, "bytes")));
}

Module load(const fs::path &artifact) {
    auto payload = record();
    put(payload.get(), "format", "ccamr-ir");
    put(payload.get(), "encoding", "hex");
    put(payload.get(), "bytes", to_hex(read_file(artifact, max_artifact_bytes)));
    return module_step("deserialize", nullptr, payload.get());
}

void run(const mlvm_ir_module *semantic) {
    const auto bytecode = module_step("lower", semantic, nullptr);
    const auto result = step("execute", bytecode.get());
    const auto *scalar = mlvm_k_get(result.get(), "value");
    const auto *value = mlvm_k_get(scalar, "value");
    if (!value) {
        throw std::runtime_error("CCAMR returned no scalar record");
    }
    switch (value->kind) {
        case MLVM_K_NULL:
            std::cout << "nil";
            break;
        case MLVM_K_BOOL:
            std::cout << (value->as.boolean ? "true" : "false");
            break;
        case MLVM_K_INTEGER:
            std::cout << value->as.integer;
            break;
        case MLVM_K_NUMBER:
            std::cout.precision(std::numeric_limits<double>::max_digits10);
            std::cout << value->as.number;
            break;
        case MLVM_K_STRING:
            if (field(scalar, "encoding") == "hex") {
                std::cout << from_hex(text(value));
            } else {
                std::cout << text(value);
            }
            break;
        default:
            throw std::runtime_error("unsupported scalar result from CCAMR");
    }
    std::cout << '\n';
}

void script(std::string_view language, const fs::path& source)
{
    const auto id = mlvm::scripting::language(language);
    if (!ex1_available(id))
        throw std::runtime_error("Extens1bl backend unavailable: " + std::string(language));
    extens1bl::Registry registry;
    mlvm::interop::register_ccamr_check(registry);
    extens1bl::Session session(registry, id);
    const auto input = read_text(source, max_source_bytes);
    try {
        const auto result = mlvm::scripting::evaluate(session, input);
        switch (result.type) {
        case EX1_NIL: return;
        case EX1_BOOL: std::cout << (result.as.boolean ? "true" : "false"); break;
        case EX1_I64: std::cout << result.as.i64; break;
        case EX1_F64:
            std::cout.precision(std::numeric_limits<double>::max_digits10);
            std::cout << result.as.f64;
            break;
        case EX1_STRING:
            std::cout.write(result.as.string.data, static_cast<std::streamsize>(result.as.string.size));
            break;
        default: throw std::runtime_error("Extens1bl returned an unsupported scalar");
        }
        std::cout << '\n';
    } catch (const extens1bl::Error& error) {
        throw std::runtime_error(source.string() + ": " + error.what());
    }
}
}

int dispatch(std::span<char *> args) {
    if (args.empty()) {
        throw UsageError("expected a command");
    }
    const std::string_view operation(args[0]);
    if ((operation == "--help" || operation == "-h") && args.size() == 1) {
        usage(std::cout);
    } else if (operation == "script" && args.size() == 2 && std::string_view(args[1]) == "--languages") {
        for (const auto& language : mlvm::scripting::languages)
            if (ex1_available(language.id))
                std::cout << language.name << '\n';
    } else if (operation == "script" && args.size() == 3) {
        script(args[1], args[2]);
    } else if (operation == "compile" && args.size() == 4 && std::string_view(args[2]) == "-o") {
        compile(args[1], args[3]);
    } else if ((operation == "verify" || operation == "run") && args.size() == 2) {
        const auto module = load(args[1]);
        if (operation == "verify") {
            const auto result = step("verify", module.get());
            std::cout << "verified: " << field(mlvm_k_get(result.get(), "value"), "dialect") << '\n';
        } else {
            run(module.get());
        }
    } else {
        throw UsageError("unsupported command or invalid arguments");
    }
    if (!std::cout.flush()) {
        throw std::runtime_error("cannot write command output");
    }
    return 0;
}
}

int main(int argc, char **argv) {
    try {
        return mlvm_cli::dispatch({argv + 1, static_cast<std::size_t>(argc - 1)});
    } catch (const mlvm_cli::UsageError &error) {
        std::cerr << "mlvm: " << error.what() << '\n';
        mlvm_cli::usage(std::cerr);
        return 2;
    } catch (const std::exception &error) {
        std::cerr << "mlvm: " << error.what() << '\n';
        return 1;
    }
}
