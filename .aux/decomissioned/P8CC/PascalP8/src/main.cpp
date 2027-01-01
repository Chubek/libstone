#include <pascalp8/compiler.hpp>

#include <fstream>
#include <iostream>

namespace {

constexpr std::string_view usage =
    "pascal-p8 [--repair] [--rewrite] [--diagnostics=json] [--trace-pipeline] [--host-intrinsics] "
    "compile INPUT OUTPUT | assembly INPUT | check INPUT | lint INPUT | run INPUT\n";

std::string read_source(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    p8code::require(bool(input), "cannot open source: " + path);
    std::string source;
    char buffer[4096];
    while (input.read(buffer, sizeof buffer) || input.gcount()) {
        const auto count = static_cast<std::size_t>(input.gcount());
        p8code::require(source.size() + count <= 1024 * 1024, "source limit exceeded");
        source.append(buffer, count);
    }
    p8code::require(input.eof() && !input.bad(), "source read error: " + path);
    return source;
}

void report(const pascalp8::FrontendResult& result, bool json, bool trace) {
    if (json) {
        std::cerr << "{\"repaired\":" << (result.repaired_source ? "true" : "false")
                  << ",\"original_diagnostics\":[";
    } else if (result.repaired_source) {
        std::cerr << "pascal-p8: applied a validated repair in memory\n";
    }
    auto print = [json](const auto& records) {
        bool first = true;
        for (const auto& record : records) {
            if (json) {
                if (record.json.empty()) continue;
                if (!first) std::cerr << ',';
                std::cerr << record.json;
                first = false;
            } else {
                constexpr const char* labels[]{"info", "note", "warning", "error", "fatal"};
                std::cerr << record.file;
                if (record.line) std::cerr << ':' << record.line << ':' << record.column;
                std::cerr << ": " << labels[static_cast<unsigned>(record.severity)]
                          << " [" << record.code << "]: " << record.message << '\n';
            }
        }
    };
    print(result.original_diagnostics);
    if (json) std::cerr << "],\"diagnostics\":[";
    print(result.diagnostics);
    if (json) {
        std::cerr << ']';
        if (trace) {
            std::cerr << ",\"stages\":[";
            for (std::size_t i = 0; i < result.stages.size(); ++i) {
                if (i) std::cerr << ',';
                std::cerr << '"' << result.stages[i] << '"';
            }
            std::cerr << ']';
        }
        std::cerr << "}\n";
    } else if (trace) {
        for (const auto& stage : result.stages) std::cerr << "stage: " << stage << '\n';
    }
}

} // namespace

int main(int argc, char** argv) {
    using namespace p8code;
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--help") {
            std::cout << usage;
            return 0;
        }
        pascalp8::CompileOptions options;
        bool json = false, trace = false, enable_host = false;
        int arg = 1;
        for (; arg < argc; ++arg) {
            const std::string_view flag = argv[arg];
            if (flag == "--repair") options.repair = true;
            else if (flag == "--rewrite") options.rewrite = true;
            else if (flag == "--diagnostics=json") json = true;
            else if (flag == "--trace-pipeline") trace = true;
            else if (flag == "--host-intrinsics") enable_host = true;
            else break;
        }
        require(argc - arg >= 2, "expected command and source file");
        const std::string_view command = argv[arg++];
        const bool compile = command == "compile";
        require(compile || command == "assembly" || command == "check" || command == "lint" ||
                    command == "run",
                "unknown command");
        require(!enable_host || command == "run", "--host-intrinsics requires run");
        require(argc - arg == (compile ? 2 : 1), "incorrect argument count");
        options.filename = argv[arg++];
        auto source = read_source(options.filename);
        auto result = command == "lint" ? pascalp8::lint(source, options) : pascalp8::translate(source, options);
        report(result, json, trace);
        if (!result.module) return 1;
        if (command == "lint") return 0;
        const auto& module = *result.module;
        if (compile) {
            std::ofstream output(argv[arg], std::ios::binary);
            require(bool(output), "cannot open output");
            output.write(reinterpret_cast<const char*>(result.object.data()),
                         static_cast<std::streamsize>(result.object.size()));
            output.close();
            require(bool(output), "cannot write output");
        } else if (command == "assembly") {
            std::cout << disassemble(module);
        } else if (command == "check") {
            std::cout << "verified\n";
        } else {
            std::optional<HostServices> host;
            if (enable_host) host.emplace(standard_host_services());
            for (const auto& value : Interpreter(module, {}, host ? &*host : nullptr).run({}).results) {
                const auto type = module.types[value.type];
                if (type.kind == Kind::sint)
                    std::cout << dynamo::sem::sext_i64(value.bits, type.arg) << '\n';
                else if (type.kind == Kind::boolean)
                    std::cout << (value.bits ? "true" : "false") << '\n';
                else if (scalar(type))
                    std::cout << value.bits << '\n';
                else
                    std::cout << "type" << value.type << '\n';
            }
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "pascal-p8: " << e.what() << '\n';
        return 1;
    }
}
