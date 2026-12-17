#include "Amalgam8Base.hpp"
#include "Publication.hpp"

#include <fstream>
#include <iostream>
#include <iterator>

namespace {
constexpr std::size_t max_script = 128 * 1024;

std::string quote(std::string_view text) {
    std::string out = "\"";
    for (char c : text) {
        switch (c) {
        case '\\': out += "\\\\"; break;
        case '"': out += "\\\""; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default: out += c;
        }
    }
    return out + "\"";
}

std::string read_script(const char* path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open input script");
    std::string script;
    char buffer[4096];
    while (in.read(buffer, sizeof buffer) || in.gcount()) {
        if (static_cast<std::size_t>(in.gcount()) > max_script - script.size())
            throw std::runtime_error("script exceeds 128 KiB limit");
        script.append(buffer, static_cast<std::size_t>(in.gcount()));
    }
    if (in.bad() || (!in.eof() && in.fail())) throw std::runtime_error("script read failed");
    if (script.find('\0') != std::string::npos)
        throw std::runtime_error("NUL bytes in scripts are unsupported");
    return script;
}

std::string make_source(const std::string& script) {
    std::string c = "static const unsigned char xtl_script[] = {";
    for (unsigned char ch : script) c += std::to_string(ch) + ",";
    c += R"(0};
static int xtl_set_global(Xtl_Interp *ip, const char *name, Xtl_Obj *value) {
    if (!value) return XTL_ERROR;
    int rc = Xtl_SetVar(ip, name, value, XTL_GLOBAL_ONLY);
    Xtl_DecrRefCount(value);
    return rc;
}
static int xtl_embedded_main(int argc, char **argv) {
    Xtl_Interp *ip = Xtl_CreateInterp();
    if (!ip) { fputs("cannot create Xtl interpreter\n", stderr); return 1; }
    Xtl_Obj *args = Xtl_NewStringObj("", 0);
    if (!args) { Xtl_DeleteInterp(ip); return 1; }
    for (int i = 1; i < argc; ++i) {
        Xtl_Obj *arg = Xtl_NewStringObj(argv[i], -1);
        int rc = arg ? Xtl_ListObjAppendElement(ip, args, arg) : XTL_ERROR;
        if (arg) Xtl_DecrRefCount(arg);
        if (rc != XTL_OK) { Xtl_DecrRefCount(args); Xtl_DeleteInterp(ip); return 1; }
    }
    if (xtl_set_global(ip, "argv", args) != XTL_OK ||
        xtl_set_global(ip, "argv0", Xtl_NewStringObj(argv[0], -1)) != XTL_OK ||
        xtl_set_global(ip, "argc", Xtl_NewIntObj(argc - 1)) != XTL_OK ||
        xtl_set_global(ip, "tcl_interactive", Xtl_NewIntObj(0)) != XTL_OK) {
        Xtl_DeleteInterp(ip); return 1;
    }
    int rc = Xtl_EvalEx(ip, (const char *)xtl_script, (int)(sizeof xtl_script - 1), 0);
    if (rc == XTL_ERROR) fprintf(stderr, "%s\n", Xtl_GetStringResult(ip));
    else if (rc == XTL_BREAK) fputs("invoked \"break\" outside of a loop\n", stderr);
    else if (rc == XTL_CONTINUE) fputs("invoked \"continue\" outside of a loop\n", stderr);
    else if (rc != XTL_OK) fprintf(stderr, "unexpected return code: %d\n", rc);
    Xtl_DeleteInterp(ip);
    return rc == XTL_OK ? 0 : 1;
}
)";
    const std::string dsl = "(library XtlEmbedded (include \"xtl.h\") "
        "(include \"stdio.h\") (c " + quote(c) +
        ") (cli \"return xtl_embedded_main(argc, argv);\"))";
    am8::Options options;
    options.mode = am8::Mode::cli;
    // The emitted byte array makes the DSL larger than its input.
    options.limits.source_bytes = 8 * max_script;
    options.limits.expansion_work = 64 * max_script;
    return am8::compile_source(dsl, "<xtl-am8-pack>", options).source;
}
}

int main(int argc, char** argv) {
    if (argc != 4 || std::string_view(argv[2]) != "-o") {
        std::cerr << "usage: xtl-am8-pack SCRIPT -o OUTPUT.cpp\n";
        return 2;
    }
    try {
        std::error_code ec;
        if (std::filesystem::equivalent(argv[1], argv[3], ec))
            throw std::runtime_error("output must not overwrite input script");
        const auto script = read_script(argv[1]);
        const auto source = make_source(script);
        am8::publish(argv[3], source);
    } catch (const std::exception& e) {
        std::cerr << "xtl-am8-pack: " << e.what() << '\n';
        return 1;
    }
}
