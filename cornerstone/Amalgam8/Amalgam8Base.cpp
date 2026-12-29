#include "REPLGen/Plugin.hpp"
#include "Amalgam8Base.hpp"
#include "Amalgamate.hpp"
#include "Publication.hpp"

#include <iostream>

namespace {
constexpr auto usage =
    "usage: amalgam8 [--api|--cli] [--deps] [--bundle] [--include-root DIR] Foo.am8\n"
    "       amalgam8 --emit-amir [--api|--cli] Foo.am8\n"
    "       amalgam8 amalgamate [-I DIR] [--external HEADER] -o OUT ENTRY\n"
    "  --emit-amir        emit checked Foo.amir.json instead of C/C++\n"
    "  --api              emit Foo.hpp (default)\n"
    "  --cli              emit a self-contained Foo.cpp with main\n"
    "  --deps             print the resolved dependency report after publication\n"
    "  --bundle           inline eligible library headers\n"
    "  --include-root DIR look for bundling inputs below DIR (default: current directory)\n"
    "  -h, --help         show this help\n";

const char* context_label(am8::Context context) {
    return context == am8::Context::c ? "C" : context == am8::Context::cpp ? "C++" : "compiler";
}

void report(const am8::Result& result) {
    for (const auto& d : result.dependencies) {
        const auto kind = d.kind == am8::DependencyKind::system ? "system" :
                          d.kind == am8::DependencyKind::bundled ? "bundled" : "external";
        std::cout << kind << '\t' << context_label(d.context) << '\t' << d.name << '\t' << d.header;
        for (const auto& i : d.include_roots) std::cout << "\tinclude=" << i;
        for (const auto& l : d.libraries) std::cout << "\tlibrary=" << l;
        if (!d.conditions.empty()) std::cout << "\tconditions=" << d.conditions;
        std::cout << '\n';
    }
    for (const auto& fragment : result.opaque_fragments)
        std::cout << "opaque\t" << context_label(fragment.context) << '\t' << fragment.role
                  << '\t' << am8::fs::path(fragment.span.file).filename().string()
                  << ':' << fragment.span.line << ':' << fragment.span.column << '\n';
}
int amalgamate(int argc, char** argv) {
    constexpr auto help = "usage: amalgam8 amalgamate [-I DIR] [--external HEADER] -o OUT ENTRY\n";
    am8::AmalgamateOptions options;
    am8::fs::path input, output;
    bool positional = false;
    auto bad = [&](std::string_view message) {
        std::cerr << "amalgam8 amalgamate: " << message << '\n' << help;
        return 2;
    };
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (!positional && (arg == "--help" || arg == "-h")) {
            std::cout << help; return 0;
        }
        if (!positional && arg == "--") { positional = true; continue; }
        if (!positional && (arg == "-I" || arg == "--external" || arg == "-o")) {
            if (++i == argc || std::string_view(argv[i]).starts_with('-'))
                return bad("missing value for " + std::string(arg));
            if (arg == "-I") options.include_roots.emplace_back(argv[i]);
            else if (arg == "--external") options.external.emplace(argv[i]);
            else if (!output.empty()) return bad("expected one output");
            else output = argv[i];
        } else if (!positional && arg.starts_with("-I") && arg.size() > 2) {
            options.include_roots.emplace_back(arg.substr(2));
        } else if (!positional && arg.starts_with('-')) {
            return bad("unknown option " + std::string(arg));
        } else if (input.empty()) input = arg;
        else return bad("expected one entry header");
    }
    if (input.empty() || output.empty()) return bad("ENTRY and -o OUT are required");
    try {
        if (am8::fs::exists(output) && am8::fs::equivalent(input, output))
            return bad("output must not overwrite the entry header");
        options.output_path = output;
        const auto text = am8::amalgamate_header(input, options);
        am8::publish(output, text);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

}

int main(int argc, char** argv) {
    using namespace am8;
    if (argc > 1 && std::string_view(argv[1]) == "amalgamate") return amalgamate(argc, argv);
    auto usage_error = [](std::string_view message) {
        std::cerr << "amalgam8: " << message << '\n' << usage;
        return 2;
    };
    Options options;
    am8::replgen_plugin::register_plugin(options.native);
    bool selected_mode = false, deps = false, emit_amir = false, positional = false;
    fs::path input;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (!positional && (arg == "-h" || arg == "--help")) {
            std::cout << usage;
            return 0;
        }
        if (!positional && arg == "--") positional = true;
        else if (!positional && (arg == "--cli" || arg == "--api")) {
            if (selected_mode) return usage_error("select exactly one output mode");
            selected_mode = true;
            options.mode = arg == "--cli" ? Mode::cli : Mode::api;
        } else if (!positional && arg == "--bundle") options.bundle = true;
        else if (!positional && arg == "--deps") deps = true;
        else if (!positional && arg == "--emit-amir") emit_amir = true;
        else if (!positional && arg == "--include-root") {
            if (++i == argc || std::string_view(argv[i]).starts_with('-'))
                return usage_error("--include-root requires a directory");
            options.include_root = argv[i];
        } else if (!positional && arg.starts_with('-')) {
            return usage_error("unknown option '" + std::string(arg) + "'");
        } else if (input.empty()) input = arg;
        else return usage_error("expected exactly one input file");
    }
    if (input.empty() || input.extension() != ".am8") return usage_error("expected an .am8 input");
    if (emit_amir && (deps || options.bundle))
        return usage_error("--emit-amir cannot be combined with --deps or --bundle");
    try {
        if (emit_amir) {
            auto output = input;
            output.replace_extension(".amir.json");
            publish(output, export_amir_file(input, options));
            return 0;
        }
        auto result = compile_file(input, options);
        auto output = input;
        output.replace_extension(options.mode == Mode::cli ? ".cpp" : ".hpp");
        publish(output, result.source);
        if (deps) report(result);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
