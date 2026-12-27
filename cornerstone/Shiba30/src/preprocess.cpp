#include "shiba30_repair.h"
#include "condition.hpp"
#include "config.hpp"
#include <sstream>
#include "macros.hpp"
#include <filesystem>
#include <fstream>
#include <cstdio>

namespace pp {
namespace fs = std::filesystem;
struct LogicalLine {
    string text;
    size_t line;
};
static vector<LogicalLine> lines(string_view input) {
    if (input.starts_with("\xef\xbb\xbf")) input.remove_prefix(3);
    vector<LogicalLine> result;
    size_t n = 1;
    while (!input.empty()) {
        LogicalLine line{{}, n};
        for (;;) {
            auto pos = input.find_first_of("\r\n");
            line.text += input.substr(0, pos);
            if (pos == string_view::npos) {
                input = {};
                break;
            }
            input.remove_prefix(pos + (input.substr(pos).starts_with("\r\n") ? 2 : 1));
            ++n;
            if (!line.text.ends_with('\\')) break;
            line.text.pop_back();
        }
        result.push_back(std::move(line));
        require(result.size() <= 2000000, "line budget exceeded");
    }
    return result;
}
struct File {
    fs::path path;
    bool provided = false;
    auto operator<=>(const File &) const = default;
};
struct Resource {
    File file;
    const char *data = nullptr;
    size_t size = 0;
    uint64_t count = limit;
    Tokens prefix, suffix, empty;
    bool found() const { return file.provided || !file.path.empty(); }
    uintmax_t byteSize() const { return file.provided ? size : fs::file_size(file.path); }
};
struct Branch {
    bool parent, active, taken, otherwise = false;
};

class Preprocessor : public Macros {
    sh_context &c;
    sh_preprocess_options options;
    std::set<File> once, included;
    File physical;
    size_t current = 1, total = 0;
    void mark(size_t line) {
        auto filename = &*c.filenames.insert(file).first;
        c.origins.push_back({c.source.size(), line, filename});
    }
    void append(string_view s) {
        require(s.size() <= limit - c.source.size(), "preprocessed output too large");
        c.source += s;
    }
    Resource locate(Tokens args, bool embed, bool probe = false, bool next = false) {
        if (args.empty() || (!args[0].is("<") && args[0].kind != literal)) args = expand(args);
        require(!args.empty(), "missing resource name");
        bool local = args[0].kind == literal && args[0].s.starts_with('"');
        size_t i = 1;
        string name;
        if (local)
            name = args[0].s.substr(1, args[0].s.size() - 2);
        else {
            require(args[0].is("<"), "expected header name");
            while (i < args.size() && !args[i].is(">"))
                name += args[i++].s;
            require(i++ < args.size(), "missing '>'");
        }
        require(!name.empty(), "empty resource name");
        Resource r;
        bool supported = true;
        auto params = slice(args, i);
        if (embed) params = expand(params);
        std::set<string> seen;
        for (size_t j = 0; j < params.size();) {
            require(embed, "tokens after header name");
            require(params[j].kind == ident, "expected embed parameter name");
            string key = params[j++].s;
            if (j + 1 < params.size() && params[j].is("::")) {
                require(params[j + 1].kind == ident, "expected embed parameter name");
                key += "::" + params[j + 1].s;
                j += 2;
            }
            if (key.size() > 4 && key.starts_with("__") && key.ends_with("__"))
                key = key.substr(2, key.size() - 4);
            require(seen.insert(key).second, "duplicate embed parameter");
            Tokens data;
            if (j < params.size() && params[j].is("(")) {
                size_t end = closing(params, j);
                data = slice(params, j + 1, end);
                j = end + 1;
            } else
                require(!one(key, {"limit", "prefix", "suffix", "if_empty"}),
                        "missing embed arguments");
            if (key == "limit") {
                for (const auto &token : data)
                    require(!token.is("defined"), "defined is not permitted in embed limit");
                r.count = Condition(data).eval();
                require(r.count <= INT64_MAX, "negative embed limit");
            } else if (key == "prefix")
                r.prefix = data;
            else if (key == "suffix")
                r.suffix = data;
            else if (key == "if_empty")
                r.empty = data;
            else {
                require(probe, "unsupported embed parameter: " + key);
                supported = false;
            }
        }
        if (!supported) return r;
        if (options.resolve) {
            const auto includer = physical.path.string();
            sh_resource_kind kind = embed ? SH_RESOURCE_EMBED
                                          : (next ? SH_RESOURCE_INCLUDE_NEXT : SH_RESOURCE_INCLUDE);
            sh_resource_request request{kind, name.c_str(), includer.c_str(), current, local, probe};
            sh_resource result{};
            auto status = options.resolve(&c, &request, &result, options.user);
            c.check(status == SH_RESOURCE_FOUND || status == SH_RESOURCE_MISSING,
                    "resource resolver failed: " + name);
            if (status == SH_RESOURCE_FOUND) {
                r.file.provided = true;
                r.size = result.size;
                if (!probe) {
                    require(!result.size || result.data, "missing resource data: " + name);
                    r.data = static_cast<const char *>(result.data);
                    if (!embed) {
                        require(result.filename && *result.filename,
                                "missing resolved header filename: " + name);
                        r.file.path = result.filename;
                    }
                }
                return r;
            }
        }
        if (options.no_filesystem) {
            require(probe, "resource not found: " + name);
            return r;
        }
        vector<fs::path> paths;
        if (!next && (local || fs::path(name).is_absolute()))
            paths.push_back(physical.path.parent_path());
        for (auto &p : c.includes)
            paths.emplace_back(p);
        if (!c.no_system && !embed) {
            std::istringstream system(shiba_includes);
            string dir;
            while (std::getline(system, dir, ';'))
                if (!dir.empty()) paths.emplace_back(dir);
        }
        for (auto &dir : paths) {
            if (next) {
                if (fs::weakly_canonical(dir) == fs::weakly_canonical(physical.path.parent_path()))
                    next = false;
                continue;
            }
            std::error_code ec;
            if (fs::is_regular_file(dir / name, ec)) {
                r.file.path = fs::canonical(dir / name);
                break;
            }
        }
        require(probe || r.found(), "resource not found: " + name);
        return r;
    }
    bool condition(const Tokens &raw) {
        Tokens temp;
        for (size_t i = 0; i < raw.size(); ++i) {
            if (i + 2 < raw.size() &&
                one(raw[i].s, {"__has_include", "__has_include_next", "__has_embed"}) &&
                raw[i + 1].is("(") && raw[i + 2].is("<")) {
                temp.push_back(raw[i++]);
                temp.push_back(raw[i++]);
                do {
                    temp.push_back(raw[i]);
                } while (++i < raw.size() && !raw[i - 1].is(">"));
                --i;
                continue;
            }
            if (!raw[i].is("defined")) {
                temp.push_back(raw[i]);
                continue;
            }
            bool paren = ++i < raw.size() && raw[i].is("(");
            if (paren) ++i;
            require(i < raw.size() && raw[i].kind == ident, "defined needs a name");
            temp.push_back(synthetic(defined(raw[i].s) ? "1" : "0", number, current));
            if (paren) require(++i < raw.size() && raw[i].is(")"), "defined needs ')'");
        }
        // A directly written <header-name> is not macro-replaced. Protect its
        // component identifiers from the ordinary expression expansion.
        for (size_t i = 0; i + 2 < temp.size(); ++i) {
            if (!one(temp[i].s, {"__has_include", "__has_include_next", "__has_embed"}) ||
                !temp[i + 1].is("(") || !temp[i + 2].is("<"))
                continue;
            for (size_t j = i + 3; j < temp.size() && !temp[j].is(">"); ++j)
                if (temp[j].kind == ident) temp[j].hidden.push_back(identifier_key(temp[j].s));
        }
        auto t = expand(temp);
        Tokens final;
        for (size_t i = 0; i < t.size(); ++i) {
            auto &x = t[i];
            if (!one(x.s,
                     {"__has_include", "__has_include_next", "__has_embed", "__has_c_attribute",
                      "__has_feature", "__building_module"})) {
                final.push_back(x);
                continue;
            }
            size_t end = closing(t, i + 1);
            Tokens arg = slice(t, i + 2, end);
            unsigned value = 0;
            if (x.is("__has_c_attribute")) {
                require((arg.size() == 1 && arg[0].kind == ident) ||
                            (arg.size() == 3 && arg[0].kind == ident && arg[1].is("::") &&
                             arg[2].kind == ident),
                        "expected attribute token");
                string key = spell(arg, true);
                if (key.size() > 4 && key.starts_with("__") && key.ends_with("__"))
                    key = key.substr(2, key.size() - 4);
                if (one(key, {"deprecated", "fallthrough", "maybe_unused", "nodiscard",
                              "noreturn", "reproducible", "unsequenced"}))
                    value = 202311;
            } else if (one(x.s, {"__has_feature", "__building_module"})) {
                // Clang's C headers use these probes for compiler extensions and modules.
                // Shiba30 has no Clang extension or module state to advertise.
                require(arg.size() == 1 && arg[0].kind == ident, "expected feature or module name");
            } else {
                auto r = locate(arg, x.is("__has_embed"), true, x.is("__has_include_next"));
                if (r.found())
                    value = x.is("__has_embed") && (!r.count || !r.byteSize()) ? 2 : 1;
            }
            final.push_back(synthetic(std::to_string(value), number, current));
            i = end;
        }
        return Condition(final).eval() != 0;
    }
    void embed(const Resource &r) {
        mark(current);
        std::ifstream in;
        if (!r.file.provided) {
            in.open(r.file.path, std::ios::binary);
            require(bool(in), "cannot open embedded resource");
        }
        auto size = std::min<uintmax_t>(r.count, r.byteSize());
        if (!size)
            append(spell(r.empty));
        else {
            append(spell(r.prefix));
            for (uintmax_t i = 0; i < size; ++i) {
                int b = r.file.provided ? static_cast<unsigned char>(r.data[i]) : in.get();
                require(b >= 0, "cannot read embedded resource");
                append(i ? "," : " ");
                append(std::to_string(b));
            }
            append(" ");
            append(spell(r.suffix));
        }
        append("\n");
    }
    void pragma(const Tokens &t, size_t line, unsigned depth) {
        if (t.empty()) return;
        mark(line);
        auto name = t[0].s, arg = spell(slice(t, 1), true);
        c.pragmas.push_back({name, arg, line});
        if (name == "once")
            once.insert(physical.provided ? physical : File{fs::weakly_canonical(physical.path)});
        else if (auto hook = c.hooks.find({SH_PRAGMA, name}); hook != c.hooks.end()) {
            auto generated = c.invoke(SH_PRAGMA, name, arg, arg, line);
            if (hook->second.language == "lua") {
                auto inputFile = physical;
                process(generated, inputFile, line, depth + 1, file);
            } else {
                append(generated);
                append("\n");
            }
        } else if (name == "shiba" && t.size() > 1 && t[1].is("error"))
            throw std::runtime_error(arg);
        else {
            append("#pragma ");
            append(spell(t, true));
            append("\n");
        }
    }
    void flush(Tokens &pending, unsigned depth) {
        if (pending.empty()) return;
        Tokens pragmaTokens;
        size_t previous = 0;
        expand(pending, 0, [&](Token &&x) {
            if (x.kind == other && x.s.find_first_of("\\\"'") != string::npos)
                throw std::runtime_error("invalid token or unterminated literal");
            if (!pragmaTokens.empty() || x.is("_Pragma")) {
                pragmaTokens.push_back(std::move(x));
                if (pragmaTokens.size() < 4) return;
                require(pragmaTokens[1].is("(") && pragmaTokens[2].kind == literal &&
                            pragmaTokens[3].is(")"),
                        "bad _Pragma");
                auto &s = pragmaTokens[2].s;
                string inner;
                for (size_t j = s.find('"') + 1; j + 1 < s.size(); ++j) {
                    if (s[j] == '\\' && (s[j + 1] == '\\' || s[j + 1] == '"')) ++j;
                    inner += s[j];
                }
                if (previous) append("\n");
                pragma(tokenize(inner), pragmaTokens.front().line, depth);
                pragmaTokens.clear();
                previous = 0;
            } else {
                if (previous) append(previous != x.line ? "\n" : " ");
                if (previous != x.line) mark(x.line);
                append(x.s);
                previous = x.line;
            }
        });
        require(pragmaTokens.empty(), "bad _Pragma");
        pending.clear();
        if (previous) append("\n");
    }
    void process(string_view text, const File &inputFile, size_t first, unsigned depth,
                 string logicalName = {}) {
        require(depth <= 100 && text.size() <= limit - total, "include/extension budget exceeded");
        total += text.size();
        auto savedFile = file;
        auto savedPath = physical;
        auto savedLine = current;
        physical = inputFile;
        file = logicalName.empty() ? inputFile.path.string() : std::move(logicalName);
        c.logicalFile = file;
        int64_t delta = first - 1;
        vector<Branch> branches;
        require(text.find(char(0)) == string_view::npos, "NUL in source");
        Tokens pending;
        bool comment = false;
        auto input = lines(text);
        for (size_t i = 0; i < input.size(); ++i) {
            current = input[i].line + delta;
            auto t = scan(input[i].text, comment, current);
            if (t.empty()) continue;
            bool live = branches.empty() || branches.back().active;
            if (!hash(t.front())) {
                if (live) {
                    if (!pending.empty()) t[0].space = true;
                    pending.insert(pending.end(), t.begin(), t.end());
                    require(pending.size() <= 2000000, "token budget exceeded");
                }
                continue;
            }
            flush(pending, depth);
            if (t.size() == 1) continue;
            string cmd = t[1].s;
            auto args = slice(t, 2);
            auto test = [&] {
                if (cmd == "if" || cmd == "elif") return condition(args);
                require(args.size() == 1 && args[0].kind == ident, "expected macro name");
                return defined(args[0].s) != cmd.ends_with("ndef");
            };
            if (one(cmd, {"if", "ifdef", "ifndef"})) {
                bool ok = live && test();
                branches.push_back({live, ok, ok});
            } else if (one(cmd, {"elif", "elifdef", "elifndef", "else", "endif"})) {
                require(!branches.empty(), "unmatched #" + cmd);
                auto &b = branches.back();
                if (cmd == "else" || cmd == "endif") require(args.empty(), "tokens after #" + cmd);
                if (cmd == "endif") {
                    branches.pop_back();
                    continue;
                }
                require(!b.otherwise, "branch after #else");
                b.otherwise = cmd == "else";
                b.active = b.parent && !b.taken && (b.otherwise || test());
                b.taken |= b.active;
            } else if (!live)
                continue;
            else if (cmd == "begin") {
                require(args.size() >= 3 && args[0].is("(") && args[1].kind == ident &&
                            args.back().is(")"),
                        "expected #begin(language, options)");
                auto name = args[1].s;
                string opts = spell(slice(args, 2, args.size() - 1), true), body;
                if (opts.starts_with(",")) opts.erase(0, 1);
                for (++i; i < input.size(); ++i) {
                    auto &s = input[i].text;
                    auto p = s.find_first_not_of(" \t");
                    if (p != string::npos && s[p] == '#') {
                        auto end = tokenize(s);
                        if (end.size() > 1 && end[1].is("end")) {
                            require(end.size() == 5 && end[2].is("(") && end[3].is(name) &&
                                        end[4].is(")"),
                                    "mismatched #end(" + name + ")");
                            break;
                        }
                    }
                    if (name == "Lua" && p != string::npos && s.compare(p, 2, "//") == 0)
                        body += "\n";
                    else
                        body += s + "\n";
                }
                require(i < input.size(), "unterminated #begin(" + name + ")");
                if (live) {
                    // A complete translation-unit prefix is available for AST queries.
                    sh_context snapshot;
                    snapshot.source = c.source;
                    snapshot.file = file;
                    snapshot.atx = c.atx;
                    try {
                        parse_c(snapshot);
                        c.trees[0] = std::move(snapshot.trees[0]);
                    } catch (const std::runtime_error &) {
                        c.trees[0] = Tree{};
                    }
                    auto generated = c.invoke(SH_BLOCK, name, opts, body, current);
                    c.trees[0] = Tree{};
                    process(generated, inputFile, current, depth + 1, file);
                }
            } else if (cmd == "define")
                define(args);
            else if (cmd == "undef") {
                require(args.size() == 1 && args[0].kind == ident, "bad #undef");
                undefine(args[0].s);
            } else if (cmd == "pragma")
                pragma(args, current, depth);
            else if (cmd == "error")
                throw std::runtime_error("#error " + spell(args, true));
            else if (cmd == "warning") {
                auto text = spell(args, true);
                require(c.diagnostics.report("shiba.preprocess.warning", SH_DIAG_WARNING,
                                             text, {}, file, current),
                        "diagnostic reporting failed");
                string message =
                    file + ":" + std::to_string(current) + ": warning: " + text + "\n";
                if (c.stderrWriter)
                    c.check(c.stderrWriter(c.stderrUser, message.data(), message.size()),
                            "stderr write failed");
                else
                    std::fwrite(message.data(), 1, message.size(), stderr);
            } else if (cmd == "include" || cmd == "import" || cmd == "include_next") {
                require(cmd != "import" || c.imports, "#import disabled");
                auto r = locate(args, false, false, cmd == "include_next");
                if (once.contains(r.file)) continue;
                if (cmd == "import") {
                    once.insert(r.file);
                    if (included.contains(r.file)) continue;
                }
                included.insert(r.file);
                auto n = r.byteSize();
                require(n <= limit - total, "header too large");
                string header;
                if (r.file.provided) {
                    if (n) header.assign(r.data, n);
                } else {
                    std::ifstream in(r.file.path, std::ios::binary);
                    header.resize(n);
                    require(bool(in.read(header.data(), n)), "cannot read header");
                }
                process(header, r.file, 1, depth + 1);
            } else if (cmd == "embed")
                embed(locate(args, true));
            else if (cmd == "line") {
                auto a = expand(args);
                require(!a.empty() && a.size() <= 2 && a[0].kind == number &&
                            a[0].s.find_first_not_of("0123456789") == string::npos,
                        "bad #line");
                auto n = std::stoll(a[0].s);
                require(n > 0 && n <= INT32_MAX, "#line out of range");
                if (a.size() == 2) {
                    require(a[1].kind == literal && a[1].s.starts_with('"'),
                            "bad #line filename");
                    file = a[1].s.substr(1, a[1].s.size() - 2);
                    c.logicalFile = file;
                }
                if (i + 1 < input.size()) delta = n - int64_t(input[i + 1].line);
            } else {
                auto arg = spell(args, true);
                auto generated = c.invoke(SH_DIRECTIVE, cmd, arg, arg, current);
                process(generated, inputFile, current, depth + 1, file);
            }
        }
        require(!comment, "unterminated comment");
        require(branches.empty(), "missing #endif");
        flush(pending, depth);
        file = savedFile;
        c.logicalFile = file;
        physical = savedPath;
        current = savedLine;
    }

  public:
    explicit Preprocessor(sh_context &ctx, sh_preprocess_options opt = {}) : c(ctx), options(opt) {}
    void run() {
        struct ActiveMacros {
            sh_context &ctx;
            ~ActiveMacros() { ctx.activeMacros = nullptr; }
        } active{c};
        c.activeMacros = this;
        for (auto d : c.defines) {
            size_t pos = d.find('=');
            if (pos == string::npos)
                d += " 1";
            else
                d[pos] = ' ';
            define(tokenize(d));
        }
        try {
            process(c.original, File{c.file, bool(options.no_filesystem)}, 1, 0);
        } catch (const std::exception &e) {
            // Preserve the logical location while still inside the preprocessor:
            // resetTranslation() discards it after a failed translation.
            c.diagnostics.report("shiba.preprocess", SH_DIAG_ERROR, e.what(), {}, file, current);
            throw std::runtime_error(file + ":" + std::to_string(current) + ": " + e.what());
        }
    }
};
} // namespace pp
void sh_context::preprocess() {
    if (preparer == "c23") {
        pp::Preprocessor(*this).run();
        return;
    }
    customPrepared = true;
    generatedFile = file + " (prepared)";
    preparing = true;
    struct Guard { bool &running; ~Guard() { running = false; } } guard{preparing};
    source = invoke(SH_PREPARE, preparer, file, original, 1);
    // Mappings are claims by the provider: admit only exact byte identity.
    vector<PreparedMapping> merged;
    for (const auto &m : preparedMappings) {
        require(m.end <= source.size() &&
                string_view(source).substr(m.begin,m.end-m.begin) ==
                string_view(original).substr(m.original,m.end-m.begin),
                "preparation mapping does not identify copied original bytes");
        if (!merged.empty() && merged.back().end == m.begin &&
                merged.back().original + merged.back().end - merged.back().begin == m.original) {
            merged.back().end = m.end;
        } else merged.push_back(m);
    }
    preparedMappings.swap(merged);
}
std::optional<ShibaDiagnostics::Span> sh_context::preparedSpan(size_t begin, size_t end) const {
    if (begin > end || end > source.size()) return {};
    if (source == original) return std::pair{begin,end};
    auto it = std::upper_bound(preparedMappings.begin(),preparedMappings.end(),begin,
        [](size_t off,const auto &m) { return off < m.begin; });
    if (it == preparedMappings.begin()) return {};
    --it;
    // At a generated boundary, do not claim a physical insertion point.
    if (begin < it->begin || end > it->end ||
            (begin == end && ((begin == it->end && begin != source.size()) ||
                            (begin == it->begin && begin != 0)))) return {};
    return std::pair{it->original + begin-it->begin,it->original + end-it->begin};
}

void sh_context::resetTranslation() noexcept {
    stage = idle;
    file.clear();
    original.clear();
    source.clear();
    output.clear();
    payload.clear();
    target.clear();
    format.clear();
    sink.clear();
    path.clear();
    for (auto &tree : trees) {
        tree.nodes.clear();
        tree.root = SH_NONE;
    }
    extensionNodes.clear();
    ir.clear();
    edges.clear();
    pragmas.clear();
    origins.clear();
    filenames.clear();
    logicalFile.clear();
    generatedFile.clear();
    preparedMappings.clear();
    customPrepared = preparing = false;
}
void sh_context::setInput(const void *data, size_t size, const char *filename) {
    require((data || !size) && size <= limit, "invalid input or exceeds 64 MiB");
    // Both arguments may refer to a previous result.
    string inputBytes(size ? static_cast<const char *>(data) : "", size);
    string inputFile = filename ? filename : "<input>";
    resetTranslation();
    error.clear();
    stage = input;
    original = std::move(inputBytes);
    file = std::move(inputFile);
    repairRawMode = false;
    resetSemantics();
    diagnostics.reset(file, original);
    sh_repair_clear_results(this);
    require(original.find('\0') == string::npos, "NUL in source");
}
int sh_preprocess(sh_context *c, const void *data, size_t size, const char *filename,
                  const sh_preprocess_options *options) {
    return c && c->withTranslation([&] {
        auto opt = options ? *options : sh_preprocess_options{};
        c->setInput(data, size, filename);
        c->no_pp = false;
        c->imports = opt.allow_import;
        c->no_system = opt.no_system_includes;
        c->no_scripts = opt.no_scripts;
        pp::Preprocessor(*c, opt).run();
        c->output = c->source;
        c->stage = sh_context::done;
    });
}
