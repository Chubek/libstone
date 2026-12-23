#include "dombuild/beeld_parser.h"
#include "dombuild/project.h"
#include "dombuild/buildlet.h"
#include "glob/glob.h"
#include <fstream>
#include <sstream>
#include <stack>
#include <stdexcept>
#include <cctype>
#include <filesystem>
#include <algorithm>

namespace dombuild {

// ── Forward declarations ───────────────────────────────────────────

enum class TokenKind {
    Eof, Identifier, String, Number,
    Lbrace, Rbrace, Lbracket, Rbracket, Lparen, Rparen,
    Equal, Comma, Colon, Dot, Comment, Unknown,
};

struct Token {
    TokenKind kind = TokenKind::Unknown;
    std::string text;
    int line = 0;
    int column = 0;
};

class BeeldLexer {
public:
    explicit BeeldLexer(const std::string &source, const std::string &name);
    Token next();
    const std::string &source_name() const;
private:
    std::string source_;
    std::string name_;
    size_t pos_ = 0;
    int line_ = 1;
    int col_ = 1;
    void skip_whitespace();
    void advance();
    Token make_token(TokenKind kind, const std::string &text = "");
    Token read_char(TokenKind kind);
    Token read_comment();
    Token read_string();
    Token read_number();
    Token read_identifier();
};

// ── Lexer implementation ───────────────────────────────────────────

BeeldLexer::BeeldLexer(const std::string &source, const std::string &name)
    : source_(source), name_(name) {}

const std::string &BeeldLexer::source_name() const { return name_; }

void BeeldLexer::skip_whitespace() {
    while (pos_ < source_.size()) {
        char c = source_[pos_];
        if (c == ' ' || c == '\t' || c == '\r') { advance(); }
        else if (c == '\n') { advance(); line_++; col_ = 1; }
        else break;
    }
}

void BeeldLexer::advance() {
    if (pos_ < source_.size()) { pos_++; col_++; }
}

Token BeeldLexer::make_token(TokenKind kind, const std::string &text) {
    Token t; t.kind = kind; t.text = text; t.line = line_; t.column = col_; return t;
}

Token BeeldLexer::read_char(TokenKind kind) {
    Token t = make_token(kind, std::string(1, source_[pos_])); advance(); return t;
}

Token BeeldLexer::read_comment() {
    std::string text;
    while (pos_ < source_.size() && source_[pos_] != '\n') { text += source_[pos_]; advance(); }
    return make_token(TokenKind::Comment, text);
}

    Token BeeldLexer::read_string() {
    advance();
    std::string text;
    while (pos_ < source_.size() && source_[pos_] != '"') {
        if (source_[pos_] == '\\' && pos_ + 1 < source_.size()) {
            advance();
            switch (source_[pos_]) {
                case 'n': text += '\n'; break; case 't': text += '\t'; break;
                case '\\': text += '\\'; break; case '"': text += '"'; break;
                default: text += source_[pos_]; break;
            }
        } else { text += source_[pos_]; }
        advance();
    }
    if (pos_ == source_.size()) throw std::runtime_error(name_ + ":" + std::to_string(line_) + ": unterminated string");
    advance();
    return make_token(TokenKind::String, text);
}

Token BeeldLexer::read_number() {
    std::string text;
    if (source_[pos_] == '-') { text += '-'; advance(); }
    while (pos_ < source_.size() && std::isdigit(source_[pos_])) { text += source_[pos_]; advance(); }
    return make_token(TokenKind::Number, text);
}

Token BeeldLexer::read_identifier() {
    std::string text;
    while (pos_ < source_.size() && (std::isalnum(source_[pos_]) || source_[pos_] == '_' || source_[pos_] == '-')) {
        text += source_[pos_]; advance();
    }
    return make_token(TokenKind::Identifier, text);
}

Token BeeldLexer::next() {
    skip_whitespace();
    if (pos_ >= source_.size()) return make_token(TokenKind::Eof);
    char c = source_[pos_];
    if (c == '#') return read_comment();
    if (c == '"') return read_string();
    if (c == '{') return read_char(TokenKind::Lbrace);
    if (c == '}') return read_char(TokenKind::Rbrace);
    if (c == '[') return read_char(TokenKind::Lbracket);
    if (c == ']') return read_char(TokenKind::Rbracket);
    if (c == '(') return read_char(TokenKind::Lparen);
    if (c == ')') return read_char(TokenKind::Rparen);
    if (c == '=') return read_char(TokenKind::Equal);
    if (c == ',') return read_char(TokenKind::Comma);
    if (c == ':') return read_char(TokenKind::Colon);
    if (c == '.') return read_char(TokenKind::Dot);
    if (std::isdigit(c) || (c == '-' && pos_ + 1 < source_.size() && std::isdigit(source_[pos_ + 1])))
        return read_number();
    if (std::isalpha(c) || c == '_') return read_identifier();
    return read_char(TokenKind::Unknown);
}

// ── Recursive-descent Parser ───────────────────────────────────────

class BeeldParserImpl {
public:
    BeeldParserImpl(const std::string &source, const std::string &source_name)
        : lexer_(source, source_name) {
        std::error_code ec;
        const std::string name = lexer_.source_name();
        if (!name.empty() && name != "<string>") {
            base_dir_ = std::filesystem::absolute(std::filesystem::path(name), ec).parent_path();
            if (ec) base_dir_ = std::filesystem::path(".");
        } else {
            base_dir_ = std::filesystem::path(".");
        }
        advance();
    }

    BeeldParseResult parse() {
        result_.project.reset();
        result_.errors.clear();
        result_.warnings.clear();

        try {
            parse_file();
            if (project_) {
                project_->materialize_targets();
                result_.project = std::move(project_);
            }
        } catch (const std::runtime_error &e) {
            result_.errors.push_back(e.what());
        }

        return std::move(result_);
    }

private:
    BeeldLexer lexer_;
    Token current_;
    BeeldParseResult result_;
    std::unique_ptr<Project> project_;
    std::filesystem::path base_dir_;

    void advance() { current_ = lexer_.next(); }

    void skip_comments() {
        while (current_.kind == TokenKind::Comment) advance();
    }

    std::string loc_str() const {
        return lexer_.source_name() + ":" + std::to_string(current_.line) + ":" + std::to_string(current_.column);
    }

    void error(const std::string &msg) {
        throw std::runtime_error(loc_str() + ": " + msg);
    }

    bool match(TokenKind kind) {
        if (current_.kind == kind) { advance(); return true; }
        return false;
    }

    void expect(TokenKind kind, const std::string &ctx = "") {
        if (current_.kind != kind) {
            std::string msg = "expected token kind " + std::to_string(static_cast<int>(kind));
            if (!ctx.empty()) msg += " in " + ctx;
            msg += ", got '" + current_.text + "'";
            error(msg);
        }
        advance();
    }

    std::string expect_identifier(const std::string &ctx = "") {
        if (current_.kind != TokenKind::Identifier) {
            error("expected identifier" + (ctx.empty() ? "" : " in " + ctx) + ", got '" + current_.text + "'");
        }
        std::string id = current_.text;
        advance();
        return id;
    }

    std::string expect_string(const std::string &ctx = "") {
        if (current_.kind != TokenKind::String) {
            error("expected string" + (ctx.empty() ? "" : " in " + ctx) + ", got '" + current_.text + "'");
        }
        std::string s = current_.text;
        advance();
        return s;
    }

    // ── Top-level ────────────────────────────────────────────────

    void parse_file() {
        skip_comments();
        while (current_.kind != TokenKind::Eof) {
            skip_comments();
            if (current_.kind == TokenKind::Eof) break;
            parse_declaration();
        }
    }

    void parse_declaration() {
        std::string keyword = expect_identifier("declaration");

        if (keyword == "project") {
            parse_project();
        } else if (keyword == "import") {
            parse_import();
        } else if (keyword == "profile") {
            parse_profile();
        } else if (keyword == "buildlet" || keyword == "builtlet") {
            parse_buildlet();
        } else if (keyword == "toolchain") {
            parse_toolchain();
        } else if (keyword == "option") {
            parse_option();
        } else if (keyword == "default") {
            parse_default();
        } else if (keyword == "lua") {
            parse_lua_block();
        } else if (keyword == "meta") {
            parse_meta_block();
        } else {
            error("unexpected keyword '" + keyword + "'");
        }
    }

    // ── Project ─────────────────────────────────────────────────

    void parse_project() {
        if (project_) error("only one project declaration is allowed");
        std::string name;
        if (current_.kind == TokenKind::String) {
            name = expect_string("project name");
        }

        ProjectOptions opts;
        opts.name = name;
        expect(TokenKind::Lbrace, "project block");

        project_ = std::make_unique<Project>(opts);

        while (current_.kind != TokenKind::Rbrace && current_.kind != TokenKind::Eof) {
            skip_comments();
            if (current_.kind == TokenKind::Rbrace) break;
            parse_statement_in_project();
        }
        expect(TokenKind::Rbrace, "project block close");

        if (project_) {
            project_->materialize_targets();
        }

    }

    void parse_statement_in_project() {
        std::string key = expect_identifier("project statement");

        if (key == "overarching_language") {
            expect(TokenKind::Equal);
            project_->options().overarching_language = expect_string("overarching_language");
        } else if (key == "mode") {
            expect(TokenKind::Equal);
            std::string mode_str = expect_string("mode");
            if (mode_str == "direct") project_->set_mode(DOMBUILD_MODE_DIRECT);
            else if (mode_str == "meta") project_->set_mode(DOMBUILD_MODE_META);
            else if (mode_str == "hybrid") project_->set_mode(DOMBUILD_MODE_HYBRID);
            else error("unknown mode '" + mode_str + "'");
        } else if (key == "meta_backend") {
            expect(TokenKind::Equal);
            std::string be = expect_string("meta_backend");
            if (be == "make") project_->options().meta_backend = DOMBUILD_BACKEND_MAKE;
            else if (be == "ninja") project_->options().meta_backend = DOMBUILD_BACKEND_NINJA;
            else if (be == "cmake") project_->options().meta_backend = DOMBUILD_BACKEND_CMAKE;
            else if (be == "meson") project_->options().meta_backend = DOMBUILD_BACKEND_MESON;
            else if (be == "bazel") project_->options().meta_backend = DOMBUILD_BACKEND_BAZEL;
            else error("unknown backend '" + be + "'");
        } else if (key == "hermetic") {
            parse_hermetic_block();
        } else if (key == "option") {
            parse_option();
        } else if (key == "profile") {
            parse_profile();
        } else if (key == "buildlet" || key == "builtlet") {
            parse_buildlet();
        } else if (key == "import") {
            parse_import();
        } else if (key == "default") {
            parse_default();
        } else {
            // assignment
            if (current_.kind == TokenKind::Equal) {
                advance();
                parse_value(); // skip value
            } else {
                error("unexpected token in project: '" + key + "'");
            }
        }
    }

    void parse_hermetic_block() {
        expect(TokenKind::Lbrace);
        HermeticPolicy policy;
        while (current_.kind != TokenKind::Rbrace && current_.kind != TokenKind::Eof) {
            skip_comments();
            if (current_.kind == TokenKind::Rbrace) break;
            std::string key = expect_identifier("hermetic");
            expect(TokenKind::Equal);
            std::string val = expect_string("hermetic value");
            if (key == "environment") policy.environment = val;
            else if (key == "network") policy.network = val;
            else if (key == "undeclared_reads") policy.undeclared_reads = val;
            else if (key == "undeclared_writes") policy.undeclared_writes = val;
            else if (key == "timestamps") policy.timestamps = val;
        }
        expect(TokenKind::Rbrace);
        if (project_) project_->set_hermetic_policy(policy);
    }

    // ── Import ──────────────────────────────────────────────────

    void parse_import() {
        std::string path = expect_string("import path");
        std::string alias;
        if (current_.kind == TokenKind::Identifier && current_.text == "as") {
            advance();
            alias = expect_identifier("import alias");
        }
        if (project_) project_->set_import(path, alias);
        if (!project_) error("import requires a project declaration");
        auto module_path = base_dir_ / path;
        std::ifstream input(module_path);
        if (!input) {
            if (lexer_.source_name() == "<string>") {
                result_.warnings.push_back("unresolved import: " + path);
                return;
            }
            error("cannot open import: " + module_path.string());
        }
        static thread_local StringList import_stack;
        const auto canonical = std::filesystem::weakly_canonical(module_path).string();
        if (import_stack.size() >= 64 || std::find(import_stack.begin(), import_stack.end(), canonical) != import_stack.end())
            error("cyclic or excessively nested import: " + path);
        import_stack.push_back(canonical);
        struct ImportGuard { StringList &stack; ~ImportGuard() { stack.pop_back(); } } guard{import_stack};
        std::ostringstream text; text << input.rdbuf();
        BeeldParser parser;
        auto module = parser.parse_string("project \"__module\" {\n" + text.str() + "\n}", canonical);
        if (!module.errors.empty()) error("import " + path + ": " + module.errors.front());
        if (!module.project) error("invalid import: " + path);
        auto buildlets = module.project->take_buildlets();
        for (auto &b : buildlets) {
            if (!alias.empty()) {
                StringList dependencies;
                for (const auto &dep : b->dependencies()) dependencies.push_back(alias + "." + dep);
                b->set_dependencies(dependencies);
                b->set_name(alias + "." + b->name());
            }
            if (project_->find_buildlet(b->name())) error("duplicate imported buildlet: " + b->name());
            project_->add_buildlet(std::move(b));
        }
    }

    // ── Profile ─────────────────────────────────────────────────

    void parse_profile() {
        std::string name = expect_string("profile name");
        expect(TokenKind::Lbrace);
        while (current_.kind != TokenKind::Rbrace && current_.kind != TokenKind::Eof) {
            skip_comments();
            if (current_.kind == TokenKind::Rbrace) break;
            std::string key = expect_identifier("profile field");
            expect(TokenKind::Equal);
            if (current_.kind == TokenKind::String) {
                auto value = expect_string("profile value");
                if (project_) project_->options().variables["profile." + name + "." + key] = value;
            } else parse_value();
        }
        expect(TokenKind::Rbrace);
    }

    // ── Buildlet ────────────────────────────────────────────────

    void parse_buildlet() {
        std::string name = expect_string("buildlet name");
        if (!project_) error("buildlet requires a project block");
        if (name.empty() || project_->find_buildlet(name)) error("empty or duplicate buildlet name: " + name);
        auto buildlet = std::make_unique<Buildlet>(name);

        expect(TokenKind::Lbrace);
        while (current_.kind != TokenKind::Rbrace && current_.kind != TokenKind::Eof) {
            skip_comments();
            if (current_.kind == TokenKind::Rbrace) break;
            parse_buildlet_statement(*buildlet);
        }
        expect(TokenKind::Rbrace);

        if (project_) project_->add_buildlet(std::move(buildlet));
    }

    void parse_buildlet_statement(Buildlet &bl) {
        std::string key = expect_identifier("buildlet statement");

        if (key == "kind") {
            expect(TokenKind::Equal);
            std::string kind = expect_string("kind");
            if (kind == "executable") bl.set_kind(DOMBUILD_KIND_EXECUTABLE);
            else if (kind == "static_library") bl.set_kind(DOMBUILD_KIND_STATIC_LIBRARY);
            else if (kind == "shared_library") bl.set_kind(DOMBUILD_KIND_SHARED_LIBRARY);
            else if (kind == "object_library") bl.set_kind(DOMBUILD_KIND_OBJECT_LIBRARY);
            else if (kind == "module") bl.set_kind(DOMBUILD_KIND_MODULE);
            else if (kind == "package") bl.set_kind(DOMBUILD_KIND_PACKAGE);
            else if (kind == "generated") bl.set_kind(DOMBUILD_KIND_GENERATED);
            else if (kind == "test") bl.set_kind(DOMBUILD_KIND_TEST);
            else if (kind == "benchmark") bl.set_kind(DOMBUILD_KIND_BENCHMARK);
            else if (kind == "example") bl.set_kind(DOMBUILD_KIND_EXAMPLE);
            else if (kind == "phony") bl.set_kind(DOMBUILD_KIND_PHONY);
            else if (kind == "custom") bl.set_kind(DOMBUILD_KIND_CUSTOM);
            else error("unknown buildlet kind '" + kind + "'");
        } else if (key == "language") {
            expect(TokenKind::Equal);
            bl.set_language(expect_string("language"));
        } else if (key == "languages") {
            expect(TokenKind::Equal);
            bl.set_languages(parse_string_list());
        } else if (key == "sources") {
            expect(TokenKind::Equal);
            for (auto &s : parse_string_list_or_glob("sources")) bl.add_source(s);
        } else if (key == "headers") {
            expect(TokenKind::Equal);
            for (auto &h : parse_string_list_or_glob("headers")) bl.add_header(h);
        } else if (key == "dependencies") {
            expect(TokenKind::Equal);
            for (auto &d : parse_string_list()) bl.add_dependency(d);
        } else if (key == "public_include_dirs") {
            expect(TokenKind::Equal);
            for (auto &d : parse_string_list()) bl.add_public_include_dir(d);
        } else if (key == "private_include_dirs") {
            expect(TokenKind::Equal);
            for (auto &d : parse_string_list()) bl.add_private_include_dir(d);
        } else if (key == "defines") {
            expect(TokenKind::Equal);
            for (auto &d : parse_string_list()) bl.add_define(d);
        } else if (key == "compile_options") {
            expect(TokenKind::Equal);
            bl.set_compile_options(parse_string_list());
        } else if (key == "link_options") {
            expect(TokenKind::Equal);
            bl.set_link_options(parse_string_list());
        } else if (key == "output") {
            expect(TokenKind::Equal);
            bl.add_output(expect_string("output"));
        } else if (key == "outputs") {
            expect(TokenKind::Equal);
            for (auto &o : parse_string_list()) bl.add_output(o);
        } else if (key == "action") {
            parse_action(bl);
        } else {
            if (current_.kind == TokenKind::Equal) {
                advance();
                parse_value();
            }
        }
    }

    void parse_action(Buildlet &bl) {
        std::string kind = expect_string("action kind");
        BuildAction action;
        action.kind = kind;

        expect(TokenKind::Lbrace);
        while (current_.kind != TokenKind::Rbrace && current_.kind != TokenKind::Eof) {
            skip_comments();
            if (current_.kind == TokenKind::Rbrace) break;

            std::string key = expect_identifier("action field");
            expect(TokenKind::Equal);

            if (key == "argv") {
                action.argv = parse_string_list();
            } else if (key == "cwd") {
                action.cwd = expect_string("cwd");
            } else if (key == "depfile") {
                action.depfile = expect_string("depfile");
            } else if (key == "inputs") {
                action.inputs = parse_string_list_or_glob("inputs");
            } else if (key == "outputs") {
                action.outputs = parse_string_list_or_glob("outputs");
            } else if (key == "env") {
                action.env = parse_string_map();
            } else if (key == "timeout") {
                if (current_.kind != TokenKind::Number) error("timeout requires integer seconds");
                try { action.timeout = std::stod(current_.text); }
                catch (const std::exception &) { error("invalid timeout"); }
                if (action.timeout < 0) error("timeout must be non-negative");
                advance();
            } else {
                parse_value();
            }
        }
        expect(TokenKind::Rbrace);

        if (!action.argv.empty()) {
            action.command = action.argv.front();
        }
        bl.add_action(action);
    }

    // ── Toolchain ───────────────────────────────────────────────

    void parse_toolchain() {
        expect_string("toolchain name");
        expect(TokenKind::Lbrace);
        while (current_.kind != TokenKind::Rbrace && current_.kind != TokenKind::Eof) {
            skip_comments();
            if (current_.kind == TokenKind::Rbrace) break;
            parse_assignment();
        }
        expect(TokenKind::Rbrace);
    }

    // ── Option ──────────────────────────────────────────────────

    void parse_option() {
        expect_identifier("option name");
        expect(TokenKind::Equal);
        parse_value();
    }

    // ── Default ─────────────────────────────────────────────────

    void parse_default() {
        expect(TokenKind::Equal);
        auto defaults = parse_string_list();
        if (project_) {
            for (auto &d : defaults) project_->options().default_targets.push_back(d);
        }
    }

    // ── Lua block ───────────────────────────────────────────────

    void parse_lua_block() {
        expect(TokenKind::Lbrace);
        int depth = 1;
        while (current_.kind != TokenKind::Eof && depth > 0) {
            if (current_.kind == TokenKind::Lbrace) depth++;
            else if (current_.kind == TokenKind::Rbrace) depth--;
            if (depth > 0) advance();
        }
        expect(TokenKind::Rbrace);
    }

    // ── Meta block ──────────────────────────────────────────────

    void parse_meta_block() {
        expect(TokenKind::Lbrace);
        while (current_.kind != TokenKind::Rbrace && current_.kind != TokenKind::Eof) {
            skip_comments();
            if (current_.kind == TokenKind::Rbrace) break;
            parse_assignment();
        }
        expect(TokenKind::Rbrace);
    }

    // ── Helpers ─────────────────────────────────────────────────

    void parse_assignment() {
        expect_identifier("assignment key");
        if (current_.kind == TokenKind::Equal) {
            advance();
            parse_value();
        }
    }

    void parse_value() {
        if (current_.kind == TokenKind::String) advance();
        else if (current_.kind == TokenKind::Number) advance();
        else if (current_.kind == TokenKind::Identifier) {
            if (current_.text == "true" || current_.text == "false") advance();
            else {
                // function call like glob(...)
                advance();
                if (current_.kind == TokenKind::Lparen) {
                    advance();
                    while (current_.kind != TokenKind::Rparen && current_.kind != TokenKind::Eof) {
                        parse_value();
                        if (current_.kind == TokenKind::Comma) advance();
                    }
                    expect(TokenKind::Rparen);
                }
            }
        } else if (current_.kind == TokenKind::Lbracket) {
            parse_string_list();
        } else if (current_.kind == TokenKind::Lbrace) {
            advance();
            while (current_.kind != TokenKind::Rbrace && current_.kind != TokenKind::Eof) {
                parse_assignment();
                if (current_.kind == TokenKind::Comma) advance();
            }
            expect(TokenKind::Rbrace);
        } else {
            error("expected value, got '" + current_.text + "'");
        }
    }

    StringList parse_string_list() {
        StringList list;
        expect(TokenKind::Lbracket);
        while (current_.kind != TokenKind::Rbracket && current_.kind != TokenKind::Eof) {
            skip_comments();
            if (current_.kind == TokenKind::Rbracket) break;
            list.push_back(expect_string("list element"));
            if (current_.kind == TokenKind::Comma) advance();
        }
        expect(TokenKind::Rbracket);
        return list;
    }

    StringMap parse_string_map() {
        StringMap map;
        expect(TokenKind::Lbrace);
        while (current_.kind != TokenKind::Rbrace && current_.kind != TokenKind::Eof) {
            skip_comments();
            if (current_.kind == TokenKind::Rbrace) break;
            std::string key = expect_identifier("map key");
            expect(TokenKind::Equal);
            std::string val = expect_string("map value");
            map[key] = val;
            if (current_.kind == TokenKind::Comma) advance();
        }
        expect(TokenKind::Rbrace);
        return map;
    }

    StringList parse_string_list_or_glob(const std::string &ctx) {
        if (current_.kind == TokenKind::Lbracket) return parse_string_list();
        if (current_.kind == TokenKind::Identifier && current_.text == "glob") {
            advance();
            expect(TokenKind::Lparen);
            std::string pattern = expect_string("glob pattern");
            expect(TokenKind::Rparen);

            const std::string expanded = (base_dir_ / std::filesystem::path(pattern)).string();

            std::vector<std::filesystem::path> matches;
            if (pattern.find("**") != std::string::npos) {
                matches = glob::rglob(expanded);

                // globpp's `**` matches 1+ directories. Emulate the common
                // "0+ directories" semantics by also matching the non-recursive
                // equivalent where "/**/" collapses to "/".
                if (expanded.find("/**/") != std::string::npos) {
                    std::string non_recursive = expanded;
                    while (true) {
                        const auto pos = non_recursive.find("/**/");
                        if (pos == std::string::npos) break;
                        non_recursive.replace(pos, 4, "/");
                    }
                    auto direct = glob::glob(non_recursive);
                    matches.insert(matches.end(), direct.begin(), direct.end());
                }
            } else {
                matches = glob::glob(expanded);
            }

            std::sort(matches.begin(), matches.end());
            matches.erase(std::unique(matches.begin(), matches.end()), matches.end());

            StringList out;
            out.reserve(matches.size());
            for (const auto &m : matches) {
                std::error_code ec;
                auto rel = std::filesystem::relative(m, base_dir_, ec);
                out.push_back(ec ? m.string() : rel.string());
            }

            if (out.empty()) {
                result_.warnings.push_back(loc_str() + ": glob pattern matched nothing" +
                                           (ctx.empty() ? "" : " for " + ctx) + ": " + pattern);
            }
            return out;
        }
        error("expected list or glob for " + ctx);
        return {};
    }
};

// ── Public interface ───────────────────────────────────────────────

class BeeldParser::Impl {
public:
    Impl() = default;
    BeeldParseResult parse_file(const std::string &file_path) {
        std::ifstream file(file_path);
        if (!file.is_open()) {
            BeeldParseResult result;
            result.errors.push_back("cannot open file: " + file_path);
            return result;
        }
        std::ostringstream oss;
        oss << file.rdbuf();
        return parse_string(oss.str(), file_path);
    }

    BeeldParseResult parse_string(const std::string &source, const std::string &source_name) {
        BeeldParseResult result;
        try {
            BeeldParserImpl parser(source, source_name);
            result = parser.parse();
        } catch (const std::exception &e) {
            result.errors.push_back(source_name + ": " + e.what());
        }
        if (result.project && source_name != "<string>") {
            result.project->set_file_path(source_name);
            result.project->materialize_targets();
        }
        return result;
    }
};

BeeldParser::BeeldParser() : impl_(std::make_unique<Impl>()) {}
BeeldParser::~BeeldParser() = default;

BeeldParseResult BeeldParser::parse_file(const std::string &file_path) {
    return impl_->parse_file(file_path);
}

BeeldParseResult BeeldParser::parse_string(const std::string &source, const std::string &source_name) {
    return impl_->parse_string(source, source_name);
}

} // namespace dombuild
