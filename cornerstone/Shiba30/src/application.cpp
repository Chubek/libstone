#include "shiba30.h"
#include "shiba30_app.h"
#include "shiba30_lua.h"
#include <fstream>
#include <charconv>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using std::string;
using std::string_view;
constexpr size_t inputLimit = 64u << 20;

void appendInput(string &input, const char *data, size_t size) {
    if (size > inputLimit - input.size()) throw std::runtime_error("input exceeds 64 MiB");
    input.append(data, size);
}

string readInput(const string &path, const sh_app_io &io) {
    string input;
    char buf[16384];
    if (path == "-") {
        if (!io.read_stdin) throw std::runtime_error("stdin callback is missing");
        for (;;) {
            size_t size = 0;
            if (io.read_stdin(io.stdin_user, buf, sizeof buf, &size) != 1 || size > sizeof buf)
                throw std::runtime_error("read failed");
            if (!size) return input;
            appendInput(input, buf, size);
        }
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot open " + path);
    while (file.read(buf, sizeof buf) || file.gcount())
        appendInput(input, buf, file.gcount());
    if (file.bad() || !file.eof()) throw std::runtime_error("read failed");
    return input;
}

void writeOutput(const sh_app_io &io, const void *data, size_t size) {
    if (size && (!io.write_stdout || io.write_stdout(io.stdout_user, data, size) != 1))
        throw std::runtime_error("stdout write failed");
}

void reportError(const sh_app_io &io, string_view message) noexcept {
    if (!io.write_stderr) return;
    try {
        string line = "shiba: ";
        line += message;
        line += '\n';
        io.write_stderr(io.stderr_user, line.data(), line.size());
    } catch (...) {
        // A failed diagnostic must not allow an exception to cross the C ABI.
    }
}

void run(int argc, const char *const *argv, sh_app_io &io) {
    if (argc < 0 || (argc > 0 && !argv)) throw std::runtime_error("invalid arguments");
    std::unique_ptr<sh_context, decltype(&sh_free)> ctx(sh_new(), sh_free);
    auto c = ctx.get();
    if (!c) throw std::runtime_error("cannot create context");
    auto check = [&](int ok) {
        if (!ok) throw std::runtime_error(sh_error(c));
    };
    check(sh_set_streams(
        c,
        [](void *user, const void *data, size_t size) {
            writeOutput(*static_cast<sh_app_io *>(user), data, size);
            return 1;
        },
        &io,
        [](void *user, const void *data, size_t size) {
            const auto &io = *static_cast<sh_app_io *>(user);
            return !io.write_stderr || io.write_stderr(io.stderr_user, data, size) == 1 ? 1 : 0;
        },
        &io));
    string input, target = "ast", format, sink, path;
    std::set<string> scriptSinks;
    sh_options opt{};
    for (int i = 1; i < argc; ++i) {
        if (!argv[i]) throw std::runtime_error("invalid arguments");
        string arg = argv[i];
        auto next = [&]() -> string {
            if (++i >= argc || !argv[i]) throw std::runtime_error("missing argument for " + arg);
            return argv[i];
        };
        if (arg == "--help" || arg == "-h") {
            constexpr string_view help =
                "shiba [options] [input.c|-]\n"
                "  -E  --no-preprocess  --allow-import  --no-scripts  -nostdinc  -I "
                "DIR  -D NAME[=VALUE]\n"
                "  --target ast|cst|source|graph|linear|xml|lua|tcl|xtas|c-ast|c-cst\n"
                "  --format json|sexpr|bson|yaml|raw  --sink stdout|memory|file|mmap|NAME  "
                "-o PATH\n"
                "  --pipeline FILE.mull  --atx declaration|statement|primary KIND "
                "FILE.ebnf\n"
                "  --atx-keyword SLOT KIND KEYWORD FILE.ebnf  --child KIND INDEX CHILD_KIND\n"
                "  --lua|--tcl directive|block|pragma|format|sink NAME FILE\n"
                "  --lua-stage analyze|transform|adapt FILE\n";
            writeOutput(io, help.data(), help.size());
            return;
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
            check(sh_set_pipeline(c, readInput(next(), io).c_str()));
        else if (arg == "--atx" || arg == "--atx-keyword") {
            auto slot = next(), kind = next();
            string keyword;
            if (arg == "--atx-keyword") keyword = next();
            auto grammar = readInput(next(), io);
            if (slot != "declaration" && slot != "statement" && slot != "primary")
                throw std::runtime_error("bad slot");
            sh_atx_spec spec{};
            spec.slot = slot == "declaration" ? SH_DECLARATION
                      : slot == "statement" ? SH_STATEMENT : SH_PRIMARY;
            spec.label = kind.c_str();
            spec.ebnf = grammar.c_str();
            if (arg == "--atx-keyword") spec.keyword = keyword.c_str();
            check(sh_atx_register(c, &spec));
        } else if (arg == "--child") {
            auto parent = next(), raw = next(), kind = next();
            size_t index = 0;
            auto end = raw.data() + raw.size();
            auto result = std::from_chars(raw.data(), end, index);
            if (result.ec != std::errc{} || result.ptr != end)
                throw std::runtime_error("invalid child index: " + raw);
            check(sh_contract_child(c, parent.c_str(), index, kind.c_str(), nullptr));
        } else if (arg == "--lua-stage") {
            auto phase = next();
            if (phase != "analyze" && phase != "transform" && phase != "adapt")
                throw std::runtime_error("bad Lua stage: " + phase);
            auto program = readInput(next(), io);
            check(sh_lua_stage(c,
                               phase == "analyze"     ? SH_ANALYZE
                               : phase == "transform" ? SH_TRANSFORM
                                                      : SH_ADAPT,
                               program.c_str()));
        } else if (arg == "--lua" || arg == "--tcl") {
            auto hook = next(), name = next(), program = readInput(next(), io);
            if (hook != "directive" && hook != "block" && hook != "pragma" && hook != "format" &&
                hook != "sink")
                throw std::runtime_error("bad hook");
            check(sh_script_hook(c,
                                 hook == "directive" ? SH_DIRECTIVE
                                 : hook == "block"   ? SH_BLOCK
                                 : hook == "pragma"  ? SH_PRAGMA
                                 : hook == "format"  ? SH_FORMAT
                                                     : SH_SINK,
                                 name.c_str(), arg == "--lua" ? "lua" : "tcl", program.c_str()));
            if (hook == "sink") scriptSinks.insert(name);
        } else if (arg != "-" && arg.starts_with("-"))
            throw std::runtime_error("unknown option: " + arg);
        else if (input.empty())
            input = arg;
        else
            throw std::runtime_error("expected one translation unit");
    }
    if (input.empty()) input = "-";
    if (sink.empty()) sink = path.empty() ? "stdout" : "file";
    const bool toStdout = sink == "stdout";
    const bool fileSink = sink == "file" || sink == "mmap";
    const bool scriptSink =
        !toStdout && sink != "memory" && !fileSink && scriptSinks.contains(sink);
    if (!path.empty() && !fileSink && !scriptSink)
        throw std::runtime_error("-o needs file, mmap, or a registered script sink");
    if (format.empty())
        format = target == "source" || target == "xml" || target == "lua" || target == "tcl" ||
                         target.starts_with("c-")
                     ? "raw"
                     : "json";
    opt.target = target.c_str();
    opt.format = format.c_str();
    opt.sink = sink.c_str();
    opt.path = path.c_str();
    auto src = readInput(input, io);
    check(sh_compile(c, src.data(), src.size(), input == "-" ? "<stdin>" : input.c_str(), &opt));
    if (scriptSink && path.empty()) {
        size_t size;
        const void *data = sh_output(c, &size);
        writeOutput(io, data, size);
    }
}
} // namespace

int sh_app_run(int argc, const char *const *argv, const sh_app_io *io) {
    sh_app_io callbacks = io ? *io : sh_app_io{};
    try {
        run(argc, argv, callbacks);
        return 0;
    } catch (const std::exception &e) {
        reportError(callbacks, e.what());
    } catch (...) {
        reportError(callbacks, "unexpected failure");
    }
    return 1;
}
