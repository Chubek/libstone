#include "shiba30.h"
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

using std::string;
static string readFile(const string &path) {
    std::ifstream file;
    if (path != "-") {
        file.open(path, std::ios::binary);
        if (!file) throw std::runtime_error("cannot open " + path);
    }
    std::istream &in = path == "-" ? std::cin : file;
    string s;
    char buf[16384];
    while (in.read(buf, sizeof buf) || in.gcount()) {
        s.append(buf, in.gcount());
        if (s.size() > (64u << 20)) throw std::runtime_error("input exceeds 64 MiB");
    }
    if (!in.eof()) throw std::runtime_error("read failed");
    return s;
}
int main(int argc, char **argv) {
    try {
        std::unique_ptr<sh_context, decltype(&sh_free)> ctx(sh_new(), sh_free);
        auto c = ctx.get();
        if (!c) throw std::runtime_error("cannot create context");
        auto check = [&](int ok) {
            if (!ok) throw std::runtime_error(sh_error(c));
        };
        string input, target = "ast", format, sink, path;
        sh_options opt{};
        for (int i = 1; i < argc; ++i) {
            string arg = argv[i];
            auto next = [&]() -> string {
                if (++i >= argc) throw std::runtime_error("missing argument for " + arg);
                return argv[i];
            };
            if (arg == "--help" || arg == "-h") {
                std::cout << "shiba [options] [input.c|-]\n"
                             "  -E  --no-preprocess  --allow-import  --no-scripts  -nostdinc  -I "
                             "DIR  -D NAME[=VALUE]\n"
                             "  --target ast|cst|source|graph|linear|xml|lua|tcl|xtas|c-ast|c-cst\n"
                             "  --format json|sexpr|bson|yaml|raw  --sink stdout|memory|file|mmap  "
                             "-o PATH\n"
                             "  --pipeline FILE.mull  --atx declaration|statement|primary KIND "
                             "FILE.ebnf\n"
                             "  --lua|--tcl directive|block|pragma|format NAME FILE\n";
                return 0;
            } else if (arg == "--no-preprocess")
                opt.no_preprocess = 1;
            else if (arg == "--allow-import")
                opt.allow_import = 1;
            else if (arg == "--no-scripts")
                opt.no_scripts = 1;
            else if (arg == "-nostdinc")
                opt.no_system_includes = 1;
            else if (arg == "-E")
                target = "source";
            else if (arg == "--target")
                target = next();
            else if (arg == "--format")
                format = next();
            else if (arg == "--sink")
                sink = next();
            else if (arg == "-o")
                path = next();
            else if (arg.starts_with("-I"))
                check(sh_include(c, (arg == "-I" ? next() : arg.substr(2)).c_str()));
            else if (arg.starts_with("-D"))
                check(sh_define(c, (arg == "-D" ? next() : arg.substr(2)).c_str()));
            else if (arg == "--pipeline")
                check(sh_set_pipeline(c, readFile(next()).c_str()));
            else if (arg == "--atx") {
                auto slot = next(), kind = next(), grammar = readFile(next());
                if (slot != "declaration" && slot != "statement" && slot != "primary")
                    throw std::runtime_error("bad slot");
                check(sh_atx(c,
                             slot == "declaration" ? SH_DECLARATION
                             : slot == "statement" ? SH_STATEMENT
                                                   : SH_PRIMARY,
                             kind.c_str(), grammar.c_str()));
            } else if (arg == "--lua" || arg == "--tcl") {
                auto hook = next(), name = next(), program = readFile(next());
                if (hook != "directive" && hook != "block" && hook != "pragma" && hook != "format")
                    throw std::runtime_error("bad hook");
                check(sh_script_hook(c,
                                     hook == "directive" ? SH_DIRECTIVE
                                     : hook == "block"   ? SH_BLOCK
                                     : hook == "pragma"  ? SH_PRAGMA
                                                         : SH_FORMAT,
                                     name.c_str(), arg == "--lua" ? "lua" : "tcl",
                                     program.c_str()));
            } else if (arg != "-" && arg.starts_with("-"))
                throw std::runtime_error("unknown option: " + arg);
            else if (input.empty())
                input = arg;
            else
                throw std::runtime_error("expected one translation unit");
        }
        if (input.empty()) input = "-";
        if (sink.empty()) sink = path.empty() ? "stdout" : "file";
        if (!path.empty() && sink != "file" && sink != "mmap")
            throw std::runtime_error("-o needs file or mmap sink");
        if (format.empty())
            format = target == "source" || target == "xml" || target == "lua" || target == "tcl" ||
                             target.starts_with("c-")
                         ? "raw"
                         : "json";
        opt.target = target.c_str();
        opt.format = format.c_str();
        opt.sink = sink.c_str();
        opt.path = path.c_str();
        auto src = readFile(input);
        check(
            sh_compile(c, src.data(), src.size(), input == "-" ? "<stdin>" : input.c_str(), &opt));
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "shiba: " << e.what() << '\n';
        return 1;
    }
}
