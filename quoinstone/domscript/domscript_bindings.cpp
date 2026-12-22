#include "domscript_bindings.h"

#include "../ezvizz/ezvizz.h"

#include <domscript.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace quotex {

namespace {

// Registry mapping live Domscript states to their tex output buffer.
// The C callbacks only receive a DomscriptState*, so the owning
// DomscriptBindings publishes its buffer here on initialize().
std::mutex& tex_registry_mutex() {
    static std::mutex mutex;
    return mutex;
}

std::unordered_map<DomscriptState*, std::string*>& tex_buffer_registry() {
    static std::unordered_map<DomscriptState*, std::string*> registry;
    return registry;
}

void tex_append(DomscriptState* st, const std::string& text,
                DomscriptStatus& status) {
    std::lock_guard<std::mutex> lock(tex_registry_mutex());
    auto it = tex_buffer_registry().find(st);
    if (it == tex_buffer_registry().end()) {
        DomscriptError(st, const_cast<char*>("tex: unbound Domscript state"));
        status = DOMSCRIPT_ERR;
        return;
    }
    it->second->append(text);
    status = DOMSCRIPT_OK;
}

// Render one scalar script value as text. Only the kinds with a direct
// C accessor are supported; anything else is a script-side error.
bool stringify_top(DomscriptState* st, std::string& out) {
    const DomscriptRef top = DomscriptTop(st);
    switch (DomscriptTypeOf(st, top)) {
        case DOMSCRIPT_STRING: {
            char* text = DomscriptAs_string(st, top);
            if (text == nullptr) return false;
            out = text;
            std::free(text);
            return true;
        }
        case DOMSCRIPT_INT: {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%lld",
                          static_cast<long long>(DomscriptAs_int(st, top)));
            out = buf;
            return true;
        }
        case DOMSCRIPT_FLOAT: {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.15g",
                          DomscriptAs_float(st, top));
            out = buf;
            return true;
        }
        case DOMSCRIPT_BOOL:
            out = DomscriptAs_bool(st, top) ? "true" : "false";
            return true;
        default:
            return false;
    }
}

// Minimal single-value printf: %s (any scalar), %d/%i (int),
// %f (numeric), %c (int code point), %% (literal). Flags, width, and
// precision are honored for numeric verbs; %s honors width/precision
// for padding and truncation. Anything else is an error.
bool format_printf(const std::string& fmt, const std::string& sval,
                   long long ival, double fval, bool value_is_numeric,
                   std::string& out, std::string& error) {
    out.clear();
    char buf[256];
    for (size_t i = 0; i < fmt.size();) {
        if (fmt[i] != '%') {
            out.push_back(fmt[i++]);
            continue;
        }
        if (i + 1 < fmt.size() && fmt[i + 1] == '%') {
            out.push_back('%');
            i += 2;
            continue;
        }
        size_t j = i + 1;
        std::string flags;
        while (j < fmt.size() && std::strchr("-+ #0", fmt[j]) != nullptr) {
            flags.push_back(fmt[j++]);
        }
        std::string width;
        while (j < fmt.size() && fmt[j] >= '0' && fmt[j] <= '9') {
            width.push_back(fmt[j++]);
        }
        std::string prec;
        if (j < fmt.size() && fmt[j] == '.') {
            prec.push_back(fmt[j++]);
            while (j < fmt.size() && fmt[j] >= '0' && fmt[j] <= '9') {
                prec.push_back(fmt[j++]);
            }
        }
        if (j >= fmt.size()) {
            error = "tex.printf: dangling '%' at end of format";
            return false;
        }
        const char verb = fmt[j++];
        const std::string spec = "%" + flags + width + prec;
        switch (verb) {
            case 's': {
                std::string cut = sval;
                if (!prec.empty()) {
                    const int max_len = std::atoi(prec.c_str() + 1);
                    if (max_len >= 0) {
                        cut = cut.substr(0, static_cast<size_t>(max_len));
                    }
                }
                if (!width.empty()) {
                    const int w = std::atoi(width.c_str());
                    if (w > 0 && static_cast<int>(cut.size()) < w) {
                        const char pad = flags.find('0') != std::string::npos &&
                                                 flags.find('-') == std::string::npos
                                             ? '0'
                                             : ' ';
                        if (flags.find('-') != std::string::npos) {
                            cut.append(static_cast<size_t>(w) - cut.size(), pad);
                        } else {
                            cut.insert(0, static_cast<size_t>(w) - cut.size(), pad);
                        }
                    }
                }
                out += cut;
                break;
            }
            case 'd':
            case 'i': {
                if (!value_is_numeric) {
                    error = "tex.printf: %d expects a numeric value";
                    return false;
                }
                std::snprintf(buf, sizeof(buf), (spec + verb).c_str(), ival);
                out += buf;
                break;
            }
            case 'f': {
                if (!value_is_numeric) {
                    error = "tex.printf: %f expects a numeric value";
                    return false;
                }
                std::snprintf(buf, sizeof(buf), (spec + verb).c_str(), fval);
                out += buf;
                break;
            }
            case 'c': {
                if (!value_is_numeric) {
                    error = "tex.printf: %c expects a numeric value";
                    return false;
                }
                out.push_back(static_cast<char>(ival));
                break;
            }
            default: {
                error = std::string("tex.printf: unsupported verb '%") + verb + "'";
                return false;
            }
        }
        i = j;
    }
    return true;
}

DomscriptStatus tex_print_cb(DomscriptState* st) {
    std::string text;
    if (!stringify_top(st, text)) {
        DomscriptError(st, const_cast<char*>(
                                 "tex.print expects a :String, :Int, :Float, or :Bool"));
        return DOMSCRIPT_ERR;
    }
    text.push_back('\n');
    DomscriptStatus status = DOMSCRIPT_OK;
    tex_append(st, text, status);
    return status;
}

DomscriptStatus tex_write_cb(DomscriptState* st) {
    std::string text;
    if (!stringify_top(st, text)) {
        DomscriptError(st, const_cast<char*>(
                                 "tex.write expects a :String, :Int, :Float, or :Bool"));
        return DOMSCRIPT_ERR;
    }
    DomscriptStatus status = DOMSCRIPT_OK;
    tex_append(st, text, status);
    return status;
}

// Fixed arity: tex.printf(format, value). Multi-value formatting
// composes through std.stringmod, e.g.
//   tex.print(stringmod.format("Hello {0}, {1}", a, b))
DomscriptStatus tex_printf_cb(DomscriptState* st) {
    const DomscriptRef top = DomscriptTop(st);
    const DomscriptRef fmt_ref = top - 1;
    if (DomscriptTypeOf(st, fmt_ref) != DOMSCRIPT_STRING) {
        DomscriptError(st, const_cast<char*>("tex.printf expects a format string and a value"));
        return DOMSCRIPT_ERR;
    }
    char* fmt_text = DomscriptAs_string(st, fmt_ref);
    if (fmt_text == nullptr) {
        DomscriptError(st, const_cast<char*>("tex.printf expects a format string and a value"));
        return DOMSCRIPT_ERR;
    }
    const std::string fmt = fmt_text;
    std::free(fmt_text);

    std::string sval;
    if (!stringify_top(st, sval)) {
        DomscriptError(st, const_cast<char*>(
                                 "tex.printf value must be a :String, :Int, :Float, or :Bool"));
        return DOMSCRIPT_ERR;
    }
    const DomscriptType vtype = DomscriptTypeOf(st, top);
    const bool is_numeric = vtype == DOMSCRIPT_INT || vtype == DOMSCRIPT_FLOAT;
    const long long ival = vtype == DOMSCRIPT_INT
                               ? static_cast<long long>(DomscriptAs_int(st, top))
                               : (vtype == DOMSCRIPT_FLOAT
                                          ? static_cast<long long>(DomscriptAs_float(st, top))
                                          : 0);
    const double fval = vtype == DOMSCRIPT_FLOAT
                            ? DomscriptAs_float(st, top)
                            : static_cast<double>(ival);
    std::string rendered;
    std::string error;
    if (!format_printf(fmt, sval, ival, fval, is_numeric, rendered, error)) {
        DomscriptError(st, const_cast<char*>(error.c_str()));
        return DOMSCRIPT_ERR;
    }
    rendered.push_back('\n');
    DomscriptStatus status = DOMSCRIPT_OK;
    tex_append(st, rendered, status);
    return status;
}

// ---- ezvizz control plane ----

std::unordered_map<DomscriptState*, std::string*>& ezvizz_buffer_registry() {
    static std::unordered_map<DomscriptState*, std::string*> registry;
    return registry;
}

// Read one String argument from the top of the stack.
bool string_arg(DomscriptState* st, std::string& out, const char* what) {
    const DomscriptRef top = DomscriptTop(st);
    if (DomscriptTypeOf(st, top) != DOMSCRIPT_STRING) {
        std::string msg = std::string(what) + " expects a :String argument";
        DomscriptError(st, const_cast<char*>(msg.c_str()));
        return false;
    }
    char* text = DomscriptAs_string(st, top);
    if (text == nullptr) {
        std::string msg = std::string(what) + " expects a :String argument";
        DomscriptError(st, const_cast<char*>(msg.c_str()));
        return false;
    }
    out = text;
    std::free(text);
    return true;
}

std::string* ezvizz_buffer(DomscriptState* st) {
    std::lock_guard<std::mutex> lock(tex_registry_mutex());
    auto it = ezvizz_buffer_registry().find(st);
    return it == ezvizz_buffer_registry().end() ? nullptr : it->second;
}

// Append one event line to the per-state control-plane buffer.
DomscriptStatus ezvizz_emit_cb(DomscriptState* st) {
    std::string line;
    if (!string_arg(st, line, "__ezvizz_emit")) {
        return DOMSCRIPT_ERR;
    }
    std::string* buf = ezvizz_buffer(st);
    if (buf == nullptr) {
        DomscriptError(st, const_cast<char*>("ezvizz: unbound Domscript state"));
        return DOMSCRIPT_ERR;
    }
    buf->append(line);
    buf->push_back('\n');
    return DOMSCRIPT_OK;
}

// Discard the buffered events.
DomscriptStatus ezvizz_clear_cb(DomscriptState* st) {
    std::string* buf = ezvizz_buffer(st);
    if (buf == nullptr) {
        DomscriptError(st, const_cast<char*>("ezvizz: unbound Domscript state"));
        return DOMSCRIPT_ERR;
    }
    buf->clear();
    return DOMSCRIPT_OK;
}

// Shim from the control plane to the data plane: compile the buffered
// event stream for the requested G3 backend and push the result string
// back to the script. The buffer is consumed (cleared) either way.
DomscriptStatus ezvizz_render_cb(DomscriptState* st) {
    std::string backend;
    if (!string_arg(st, backend, "__ezvizz_render")) {
        return DOMSCRIPT_ERR;
    }
    std::string events;
    {
        std::string* buf = ezvizz_buffer(st);
        if (buf == nullptr) {
            DomscriptError(st, const_cast<char*>("ezvizz: unbound Domscript state"));
            return DOMSCRIPT_ERR;
        }
        events = *buf;
        buf->clear();
    }
    // Frame the control-plane stream: script primitives emit bare event
    // lines, and the shim adds the version header G3 requires.
    if (events.rfind("ezvizz 1", 0) != 0) {
        events = "ezvizz 1\n" + events;
    }
    std::string rendered;
    std::string error;
    if (!ezvizz_render_events(events, backend, rendered, error)) {
        DomscriptError(st, const_cast<char*>(error.c_str()));
        return DOMSCRIPT_ERR;
    }
    std::vector<char> out(rendered.begin(), rendered.end());
    out.push_back('\0');
    DomscriptPush_string(st, out.data());
    return DOMSCRIPT_OK;
}

// DomTeX Domscript libraries (domtex.* modules) shipped with DOMTeX.
// They are auto-imported into every document state so domil blocks can
// use their export tables with no explicit import.
const char* kDomtexAutoImports[] = {
    "domtex.latex",        // latex
    "domtex.article",      // article
    "domtex.book",         // book
    "domtex.layout",       // layout
    "domtex.bibliography", // bibliography
    "domtex.crossref",     // crossref
    "domtex.index",        // index
    "domtex.math",         // texmath
    "domtex.page",         // page
    "domtex.reading",      // reading
    "domtex.ezvizz",       // ezvizz
};

// Make sure the Domscript module search covers the directory holding
// the domtex.* libraries: the source tree when present, otherwise the
// installed data directory. Registration goes through
// DomscriptAddModuleRoot because the runtime only observes
// DOMSCRIPT_STDLIB from the startup environment.
void ensure_domtex_module_path() {
    std::vector<std::string> candidates;
#ifdef DOMWEAVE_SOURCE_DIR
    candidates.emplace_back(std::string(DOMWEAVE_SOURCE_DIR) +
                            "/domimpl/domtex/domscript");
    candidates.emplace_back(std::string(DOMWEAVE_SOURCE_DIR) +
                            "/domimpl/domtex/domlatex/stdlib");
#endif
#ifdef DOMTEX_DOMSCRIPT_DIR
    candidates.emplace_back(DOMTEX_DOMSCRIPT_DIR);
#endif
#ifdef DOMLATEX_STDLIB_DIR
    candidates.emplace_back(DOMLATEX_STDLIB_DIR);
#endif
    for (const auto& dir : candidates) {
        std::error_code ec;
        if (!std::filesystem::is_directory(dir, ec)) {
            continue;
        }
        std::vector<char> path(dir.begin(), dir.end());
        path.push_back('\0');
        DomscriptAddModuleRoot(path.data());
    }
}

} // namespace

struct DomscriptBindings::Impl {
    Engine& engine;
    DomscriptState* state = nullptr;
    // Text accumulated through the `tex` module during one block.
    std::string tex_output;
    // Control-plane event lines accumulated through `__ezvizz_emit`.
    std::string ezvizz_events;

    explicit Impl(Engine& engine_ref) : engine(engine_ref) {}

    ~Impl() {
        if (state != nullptr) {
            std::lock_guard<std::mutex> lock(tex_registry_mutex());
            tex_buffer_registry().erase(state);
            ezvizz_buffer_registry().erase(state);
            DomscriptClose(state);
        }
    }
};

DomscriptBindings::DomscriptBindings(Engine& engine)
    : impl_(std::make_unique<Impl>(engine)) {}

DomscriptBindings::~DomscriptBindings() = default;

bool DomscriptBindings::initialize() {
    if (impl_->state != nullptr) {
        return true;
    }

    ensure_domtex_module_path();

    impl_->state = DomscriptOpen();
    if (impl_->state == nullptr) {
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(tex_registry_mutex());
        tex_buffer_registry()[impl_->state] = &impl_->tex_output;
        ezvizz_buffer_registry()[impl_->state] = &impl_->ezvizz_events;
    }

    DomscriptRegisterStdlib(impl_->state);
    if (!register_tex_module()) {
        return false;
    }
    register_ezvizz_module();
    load_domtex_libraries();
    register_token_module();
    register_node_module();
    register_font_module();
    register_pdf_module();
    return true;
}

bool DomscriptBindings::load_standard_libraries() {
    return initialize();
}

bool DomscriptBindings::execute(const std::string& script) {
    return execute_domscript_block(script);
}

bool DomscriptBindings::execute_script(const std::string& script,
                                       const std::string& chunk_name) {
    if (!initialize()) {
        return false;
    }

    std::vector<char> source(script.begin(), script.end());
    source.push_back('\0');
    std::vector<char> name(chunk_name.begin(), chunk_name.end());
    name.push_back('\0');
    return DomscriptEval(impl_->state, source.data(), name.data()) == DOMSCRIPT_OK;
}

bool DomscriptBindings::execute_file(const std::string& path) {
    std::ifstream input(path);
    if (!input) {
        return false;
    }

    std::ostringstream buffer;
    buffer << input.rdbuf();
    return execute_script(buffer.str(), path);
}

bool DomscriptBindings::execute_module(const std::string& module_name) {
    return execute_script("import " + module_name + "\n", module_name);
}

bool DomscriptBindings::execute_domscript_block(const std::string& script) {
    return execute_script(script, "<domtex-block>");
}

bool DomscriptBindings::run_script(const std::string& script) {
    return execute_script(script);
}

bool DomscriptBindings::eval(const std::string& script,
                             const std::string& chunk_name) {
    return execute_script(script, chunk_name);
}

bool DomscriptBindings::eval_with_output(const std::string& script,
                                         const std::string& chunk_name,
                                         std::string& output_out) {
    if (!initialize()) {
        return false;
    }
    impl_->tex_output.clear();
    const bool ok = execute_script(script, chunk_name);
    output_out = impl_->tex_output;
    return ok;
}

std::string DomscriptBindings::expand_script_blocks(const std::string& source,
                                                    bool handle_legacy_domscript) {
    static const std::string kDomilBegin = "\\begin{domil}";
    static const std::string kDomilEnd = "\\end{domil}";
    static const std::string kLegacyBegin = "\\begin{domscript}";
    static const std::string kLegacyEnd = "\\end{domscript}";

    std::string out;
    size_t pos = 0;
    while (pos < source.size()) {
        size_t begin = source.find(kDomilBegin, pos);
        const size_t legacy = handle_legacy_domscript ? source.find(kLegacyBegin, pos)
                                                      : std::string::npos;
        bool is_legacy = false;
        if (legacy != std::string::npos &&
            (begin == std::string::npos || legacy < begin)) {
            begin = legacy;
            is_legacy = true;
        }
        if (begin == std::string::npos) {
            out.append(source, pos, std::string::npos);
            break;
        }
        out.append(source, pos, begin - pos);
        const std::string& begin_tag = is_legacy ? kLegacyBegin : kDomilBegin;
        const std::string& end_tag = is_legacy ? kLegacyEnd : kDomilEnd;
        const size_t body_start = begin + begin_tag.size();
        const size_t end = source.find(end_tag, body_start);
        if (end == std::string::npos) {
            out.append(source, begin, std::string::npos);
            break;
        }
        const std::string body = source.substr(body_start, end - body_start);
        if (is_legacy) {
            execute_domscript_block(body);
        } else {
            std::string produced;
            if (!eval_with_output(body, "<domil-block>", produced)) {
                std::fprintf(stderr, "domtex: error in domil block; block output discarded\n");
            }
            out += produced;
        }
        pos = end + end_tag.size();
    }
    return out;
}

bool DomscriptBindings::register_tex_module() {
    if (impl_->state == nullptr) {
        return false;
    }
    char print_name[] = "__domtex_tex_print";
    char write_name[] = "__domtex_tex_write";
    char printf_name[] = "__domtex_tex_printf";
    DomscriptRegister(impl_->state, print_name, &tex_print_cb);
    DomscriptRegister(impl_->state, write_name, &tex_write_cb);
    DomscriptRegister(impl_->state, printf_name, &tex_printf_cb);

    // LuaTeX-style `tex` table: tex.print / tex.write / tex.printf.
    // Multi-value formatting composes through std.stringmod, e.g.
    //   tex.print(stringmod.format("Hello {0}", name))
    static const char* prelude =
        "let tex = %{\n"
        "  print => __domtex_tex_print,\n"
        "  write => __domtex_tex_write,\n"
        "  printf => __domtex_tex_printf,\n"
        "}\n";
    std::vector<char> source(prelude, prelude + std::strlen(prelude) + 1);
    char name[] = "<domtex-tex-prelude>";
    return DomscriptEval(impl_->state, source.data(), name) == DOMSCRIPT_OK;
}

// The ezvizz natives are thin emitters; the `ezvizz` table itself is
// defined by the domtex.ezvizz Domscript module (auto-imported), which
// keeps all formatting and QoL in script. Registration cannot fail.
bool DomscriptBindings::register_ezvizz_module() {
    if (impl_->state == nullptr) {
        return false;
    }
    char emit_name[] = "__ezvizz_emit";
    char render_name[] = "__ezvizz_render";
    char clear_name[] = "__ezvizz_clear";
    DomscriptRegister(impl_->state, emit_name, &ezvizz_emit_cb);
    DomscriptRegister(impl_->state, render_name, &ezvizz_render_cb);
    DomscriptRegister(impl_->state, clear_name, &ezvizz_clear_cb);
    return true;
}

// Best-effort auto-import of the domtex.* libraries: each module is
// attempted independently so one missing file cannot break the rest.
// Failures warn on stderr; documents that do not use the missing
// library still compile.
void DomscriptBindings::load_domtex_libraries() {
    for (const char* module : kDomtexAutoImports) {
        std::string chunk = std::string("import ") + module + "\n";
        if (!execute_script(chunk, "<domtex-autoload>")) {
            std::fprintf(stderr,
                         "domtex: warning: could not load Domscript library '%s'; "
                         "domil blocks using it will fail\n",
                         module);
        }
    }
}

void DomscriptBindings::register_token_module() {}

void DomscriptBindings::register_node_module() {}

void DomscriptBindings::register_font_module() {}

void DomscriptBindings::register_pdf_module() {}

bool DomscriptBindings::call_function(const std::string& function_name,
                                      const std::string& argument_table_source,
                                      std::string& output_out,
                                      const std::string& chunk_name) {
    const std::string script =
        std::string("tex.write(") + function_name + "(" + argument_table_source + "))";
    return eval_with_output(script, chunk_name, output_out);
}

} // namespace quotex
