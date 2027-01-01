#include "syntax.hpp"

#include <p8code/model.hpp>
#include <shiba30_diag.h>

#include <algorithm>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pascalp8::detail {
namespace {

using View = std::string_view;
using Children = std::vector<sh_id>;

constexpr char expected_code[] = "pascalp8.syntax.expected";
constexpr char lexical_code[] = "pascalp8.syntax.lexical";
constexpr char limit_code[] = "pascalp8.syntax.limit";

struct SyntaxError : std::runtime_error {
    const char* code;
    std::size_t begin, end;
    View insertion;
    std::size_t insertion_offset;
    bool machine_applicable;

    SyntaxError(const char* code, std::string message, std::size_t begin, std::size_t end,
                View insertion = {}, std::size_t insertion_offset = 0, bool machine_applicable = false)
        : std::runtime_error(std::move(message)), code(code), begin(begin), end(end),
          insertion(insertion), insertion_offset(insertion_offset), machine_applicable(machine_applicable) {}
};

enum class TokenKind { word, decimal, string, symbol, eof };
struct Lexeme {
    TokenKind kind;
    std::string text;
    std::size_t begin, end;
};

bool letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool digit(char c) { return c >= '0' && c <= '9'; }

std::vector<Lexeme> scan(View source) {
    if (source.size() > 1024 * 1024)
        throw SyntaxError(limit_code, "Pascal-P8 source exceeds 1 MiB", 0, 0);

    std::vector<Lexeme> tokens;
    std::size_t pos = 0;
    while (pos < source.size()) {
        const auto begin = pos;
        const char c = source[pos];
        const auto tail = source.substr(pos);
        if (View(" \t\r\n").find(c) != View::npos) {
            ++pos;
            continue;
        }
        if (tail.starts_with("//")) {
            const auto next = source.find('\n', pos + 2);
            pos = next == View::npos ? source.size() : next;
            continue;
        }
        if (c == '{' || tail.starts_with("(*")) {
            const View close = c == '{' ? "}" : "*)";
            const auto next = source.find(close, pos + close.size());
            if (next == View::npos)
                throw SyntaxError(lexical_code, "unterminated comment", begin, source.size());
            pos = next + close.size();
            continue;
        }

        if (tokens.size() >= p8code::max_code)
            throw SyntaxError(limit_code, "token budget exceeded", begin, begin + 1);
        if (letter(c)) {
            do { ++pos; } while (pos < source.size() && (letter(source[pos]) || digit(source[pos])));
            std::string word(source.substr(begin, pos - begin));
            for (char& ch : word)
                if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');
            tokens.push_back({TokenKind::word, std::move(word), begin, pos});
        } else if (digit(c)) {
            do { ++pos; } while (pos < source.size() && digit(source[pos]));
            tokens.push_back({TokenKind::decimal, std::string(source.substr(begin, pos - begin)), begin, pos});
        } else if (c == '\'') {
            ++pos;
            std::string value;
            bool closed = false;
            while (pos < source.size()) {
                const char ch = source[pos++];
                if (ch == '\'') {
                    if (pos == source.size() || source[pos] != '\'') {
                        closed = true;
                        break;
                    }
                    ++pos;
                }
                value += ch;
            }
            if (!closed) throw SyntaxError(lexical_code, "unterminated string", begin, pos);
            if (!p8code::valid_utf8(value))
                throw SyntaxError(lexical_code, "invalid UTF-8 string", begin, pos);
            tokens.push_back({TokenKind::string, std::move(value), begin, pos});
        } else {
            if (View("():;,.[]=<>+-*/^|").find(c) == View::npos)
                throw SyntaxError(lexical_code, "unexpected character", begin, begin + 1);
            ++pos;
            if (tail.starts_with(":=") || tail.starts_with("<=") || tail.starts_with("<>") ||
                tail.starts_with(">=") || tail.starts_with(".."))
                ++pos;
            tokens.push_back({TokenKind::symbol, std::string(source.substr(begin, pos - begin)), begin, pos});
        }
    }
    tokens.push_back({TokenKind::eof, {}, pos, pos});
    return tokens;
}

struct DepthGuard {
    unsigned& depth;
    DepthGuard(unsigned& depth, std::size_t at) : depth(depth) {
        if (depth >= 128) throw SyntaxError(limit_code, "source nesting limit", at, at);
        ++depth;
    }
    ~DepthGuard() { --depth; }
};

class Parser {
    sh_context* ctx_;
    std::vector<Lexeme> tokens_;
    std::size_t pos_ = 0;
    unsigned depth_ = 0;

    const Lexeme& peek(std::size_t ahead = 0) const {
        return tokens_[std::min(pos_ + ahead, tokens_.size() - 1)];
    }
    bool at(View word, std::size_t ahead = 0) const {
        const auto& t = peek(ahead);
        return (t.kind == TokenKind::word || t.kind == TokenKind::symbol) && t.text == word;
    }
    bool any(std::initializer_list<View> words) const {
        return std::any_of(words.begin(), words.end(), [&](View word) { return at(word); });
    }
    std::size_t begin() const { return peek().begin; }
    std::size_t end() const { return pos_ ? tokens_[pos_ - 1].end : begin(); }

    [[noreturn]] void error(std::string message, View insertion = {}) const {
        const bool complete_program = insertion == "." && peek().kind == TokenKind::eof;
        throw SyntaxError(expected_code, std::move(message), begin(), peek().end, insertion, end(),
                          complete_program);
    }
    bool eat(View word) {
        if (!at(word)) return false;
        ++pos_;
        return true;
    }
    void expect(View word) {
        if (eat(word)) return;
        const bool delimiter = word == ";" || word == ")" || word == "]" || word == ".";
        error("expected '" + std::string(word) + "'", delimiter ? word : View{});
    }

    sh_id add(View kind, std::size_t start, Children children = {}, const std::string& text = {}) {
        const std::string name = "pascalp8." + std::string(kind);
        const sh_node node{name.c_str(), text.c_str(), start, std::max(start, end()),
                           children.data(), children.size()};
        const auto id = sh_add(ctx_, SH_AST, &node);
        if (id == SH_NONE) throw std::runtime_error(sh_error(ctx_));
        return id;
    }
    sh_node get(sh_id id) const {
        sh_node node{};
        if (!sh_get(ctx_, SH_AST, id, &node)) throw std::runtime_error(sh_error(ctx_));
        return node;
    }
    sh_id leaf(TokenKind category, View kind, const char* message) {
        if (peek().kind != category) error(message);
        const auto& t = tokens_[pos_++];
        return add(kind, t.begin, {}, t.text);
    }
    sh_id name() { return leaf(TokenKind::word, "name", "expected identifier"); }
    sh_id number() { return leaf(TokenKind::decimal, "number", "expected unsigned decimal integer"); }
    sh_id selector() { return peek().kind == TokenKind::decimal ? number() : name(); }
    sh_id string() {
        if (peek().kind != TokenKind::string) error("expected Pascal string literal");
        const auto& t = tokens_[pos_++];
        if (t.text.find('\0') == std::string::npos) return add("string", t.begin, {}, t.text);
        // The Shiba C AST uses NUL-terminated node text. Encode binary string
        // payloads only when necessary; all other strings remain readable.
        std::string escaped;
        for (const char c : t.text) {
            if (c == '\\' || c == '\0') escaped += '\\';
            escaped += c == '\0' ? '0' : c;
        }
        return add("escaped-string", t.begin, {}, escaped);
    }
    sh_id boolean() {
        const auto& t = tokens_[pos_++];
        return add("boolean", t.begin, {}, t.text);
    }
    sh_id declaration_literal(bool strings) {
        const auto start = begin();
        if (eat("-")) return add("unary", start, {number()}, "-");
        if (any({"true", "false"})) return boolean();
        if (strings && peek().kind == TokenKind::string) return string();
        return number();
    }

    sh_id names() {
        const auto start = begin();
        Children ids{name()};
        while (eat(",")) ids.push_back(name());
        return add("names", start, std::move(ids));
    }
    sh_id paren_names() {
        const auto start = begin();
        expect("(");
        if (eat(")")) return add("names", start);
        auto ids = names();
        expect(")");
        return ids;
    }
    sh_id typed_names() {
        const auto start = begin();
        const auto ids = names();
        expect(":");
        return add("typed-names", start, {ids, type()});
    }
    sh_id parameters() {
        const auto start = begin();
        expect("(");
        Children groups;
        if (!eat(")")) {
            do { groups.push_back(typed_names()); } while (eat(";"));
            expect(")");
        }
        return add("parameters", start, std::move(groups));
    }
    sh_id type() {
        DepthGuard guard(depth_, begin());
        const auto start = begin();
        if (eat("set")) {
            expect("of");
            return add("set-type", start, {type()});
        }
        if (eat("array")) {
            expect("[");
            const auto size = number();
            expect("]");
            expect("of");
            return add("array-type", start, {size, type()});
        }
        if (eat("record")) {
            Children fields;
            while (!eat("end")) {
                fields.push_back(typed_names());
                expect(";");
            }
            return add("record-type", start, std::move(fields));
        }
        if (eat("sum")) {
            Children variants;
            do {
                const auto variant_start = begin();
                Children variant{name()};
                if (eat("(") && !eat(")")) {
                    do { variant.push_back(type()); } while (eat(","));
                    expect(")");
                }
                variants.push_back(add("variant", variant_start, std::move(variant)));
            } while (eat("|"));
            expect("end");
            return add("sum-type", start, std::move(variants));
        }
        if (eat("(")) {
            const auto members = names();
            expect(")");
            return add("enum-type", start, {members});
        }
        const auto& n = peek();
        if (n.kind != TokenKind::word) error("expected type");
        ++pos_;
        if (n.text == "closure" || n.text == "generator") {
            expect("of");
            return add("callable-type", start, {name()}, n.text);
        }
        if (eat("<")) {
            Children args{type()};
            if (n.text == "session") {
                expect(",");
                args.push_back(number());
                expect(",");
                args.push_back(number());
            }
            expect(">");
            return add("applied-type", start, std::move(args), n.text);
        }
        return add("named-type", start, {}, n.text);
    }

    sh_id first_argument(View callee) {
        // A single name or parenthesized name is ambiguous until the callee is
        // resolved. Keep these in expression form for user-defined routines.
        if (callee == "stack_value" &&
            ((at("set") && at("of", 1)) || (any({"closure", "generator"}) && at("of", 1)) ||
             (any({"record", "sum"}) && peek(1).kind == TokenKind::word) ||
             (at("(") && peek(1).kind == TokenKind::word && at(",", 2))))
            return type();
        return expression();
    }
    sh_id arguments(View callee = {}) {
        const auto start = begin();
        expect("(");
        Children args;
        if (!eat(")")) {
            args.push_back(first_argument(callee));
            while (eat(",")) args.push_back(expression());
            expect(")");
        }
        return add("arguments", start, std::move(args));
    }
    sh_id designator(sh_id base, Children selectors = {}) {
        const auto start = get(base).begin;
        while (any({".", "["})) {
            const auto sel = begin();
            if (eat(".")) selectors.push_back(add("field", sel, {selector()}));
            else {
                expect("[");
                const auto index = expression();
                expect("]");
                selectors.push_back(add("index", sel, {index}));
            }
        }
        if (selectors.empty()) return base;
        selectors.insert(selectors.begin(), base);
        return add("designator", start, std::move(selectors));
    }
    sh_id primary() {
        DepthGuard guard(depth_, begin());
        const auto start = begin();
        if (eat("(")) {
            const auto child = expression();
            expect(")");
            return add("group", start, {child});
        }
        if (any({"await", "not", "-"})) {
            const auto op = tokens_[pos_++].text;
            return add("unary", start, {primary()}, op);
        }
        if (peek().kind == TokenKind::decimal) return number();
        if (peek().kind == TokenKind::string) return string();
        if (any({"true", "false"})) return boolean();
        const auto base = name();
        const auto& n = tokens_[pos_ - 1].text;
        if (at("(")) return add("call", start, {base, arguments(n)});
        if ((n == "channel" || n == "mobile_channel" || n == "buffer_new" || n == "open_session") && eat("<")) {
            const auto arg = type();
            expect(">");
            return add("typed-call", start, {base, arg, arguments()});
        }
        if (eat(".")) {
            const auto sel = tokens_[pos_ - 1].begin;
            const auto field = selector();
            if (at("(")) return add("variant-call", start, {base, field, arguments()});
            return designator(base, {add("field", sel, {field})});
        }
        return designator(base);
    }
    int precedence() const {
        if (any({"=", "<>", "<", "<=", ">", ">="})) return 1;
        if (any({"+", "-", "or", "xor"})) return 2;
        if (any({"*", "div", "mod", "and", "shl", "shr"})) return 3;
        return 0;
    }
    sh_id expression(int level = 1) {
        if (level == 4) return primary();
        const auto start = begin();
        const auto first = expression(level + 1);
        if (precedence() != level) return first;
        Children chain{first};
        // List form keeps long chains shallow while preserving left associativity.
        do {
            const auto& op = tokens_[pos_++];
            chain.push_back(add("operator", op.begin, {expression(level + 1)}, op.text));
        } while (precedence() == level);
        return add("binary", start, std::move(chain));
    }
    bool starts_expression() const {
        if (peek().kind == TokenKind::word)
            return !any({"then", "do", "to", "downto", "of", "end", "else", "until", "except", "into"});
        return peek().kind == TokenKind::decimal || peek().kind == TokenKind::string || any({"(", "-"});
    }

    sh_id sequence(View terminator) {
        const auto start = begin();
        Children statements;
        while (!at(terminator)) {
            if (peek().kind == TokenKind::eof) expect(terminator);
            if (eat(";")) continue;
            statements.push_back(statement());
            if (!at(terminator)) expect(";");
        }
        return add("statements", start, std::move(statements));
    }
    sh_id compound() {
        const auto start = begin();
        expect("begin");
        const auto list = sequence("end");
        expect("end");
        return add("compound", start, {list});
    }
    sh_id assignment(std::size_t start, sh_id target, const std::string& mode) {
        const View kind = get(target).kind;
        if (kind != "pascalp8.name" && kind != "pascalp8.designator")
            error("expected assignment designator");
        expect(":=");
        return add("assign", start, {target, expression()}, mode);
    }
    sh_id statement() {
        DepthGuard guard(depth_, begin());
        const auto start = begin();
        if (at("begin")) return compound();
        if (eat("if")) {
            const auto condition = expression();
            expect("then");
            Children parts{condition, statement()};
            if (eat("else")) parts.push_back(statement());
            return add("if", start, std::move(parts));
        }
        if (eat("while")) {
            const auto condition = expression();
            expect("do");
            return add("while", start, {condition, statement()});
        }
        if (eat("repeat")) {
            const auto body = sequence("until");
            expect("until");
            return add("repeat", start, {body, expression()});
        }
        if (eat("for")) {
            const auto counter = name();
            expect(":=");
            const auto initial = expression();
            const bool down = eat("downto");
            if (!down) expect("to");
            const auto limit = expression();
            expect("do");
            return add("for", start, {counter, initial, limit, statement()}, down ? "downto" : "to");
        }
        if (eat("case")) {
            Children parts{expression()};
            expect("of");
            while (!eat("end")) {
                const auto arm_start = begin();
                const auto tag = selector();
                const auto bound = at("(") ? paren_names() : add("names", begin());
                expect(":");
                parts.push_back(add("case-arm", arm_start, {tag, bound, statement()}));
                if (!at("end")) expect(";");
            }
            return add("case", start, std::move(parts));
        }
        if (eat("try")) {
            const auto bound = name();
            expect("do");
            const auto body = statement();
            expect("except");
            return add("try", start, {bound, body, statement()});
        }
        if (eat("bind")) {
            Children destinations;
            expect("(");
            if (!eat(")")) {
                do {
                    const auto binding_start = begin();
                    const std::string mode = eat("init") ? "init" : eat("replace") ? "replace" : "";
                    destinations.push_back(add("binding", binding_start, {name()}, mode));
                } while (eat(","));
                expect(")");
            }
            const auto bindings = add("bindings", start, std::move(destinations));
            expect(":=");
            return add("bind", start, {bindings, expression()});
        }
        if (eat("unpack")) {
            const auto value = expression();
            expect("into");
            return add("unpack", start, {value, paren_names()});
        }
        if (eat("borrow_mut")) {
            const auto target = designator(name());
            expect(":=");
            return add("borrow-mut", start, {target, expression()});
        }
        if (eat("slice_set")) {
            const auto target = name();
            expect("[");
            const auto index = expression();
            expect("]");
            expect(":=");
            return add("slice-set", start, {target, index, expression()});
        }
        if (any({"checked", "wrapping", "saturating"})) {
            const auto mode = tokens_[pos_++].text;
            return add("arithmetic-mode", start, {statement()}, mode);
        }
        if (eat("return") || eat("exit")) {
            Children parts;
            if (starts_expression()) parts.push_back(expression());
            return add("return", start, std::move(parts));
        }
        if (eat("yield")) {
            Children parts;
            if (starts_expression()) parts.push_back(expression());
            return add("yield", start, std::move(parts));
        }
        if (eat("tailcall")) return add("tailcall", start, {name(), arguments()});
        if (eat("become")) {
            const auto behavior = name();
            expect("(");
            const auto state = expression();
            expect(")");
            return add("become", start, {behavior, state});
        }
        if (eat("raise")) return add("raise", start, {expression()});
        if (eat("defer")) return add("defer", start, {expression()});
        if (eat("drop")) return add("drop", start, {expression()});
        if (eat("trap")) {
            expect("(");
            const auto code = number();
            expect(")");
            return add("trap", start, {code});
        }
        if (eat("safepoint")) return add("safepoint", start);
        if (any({"init", "replace"})) {
            const auto mode = tokens_[pos_++].text;
            return assignment(start, designator(name()), mode);
        }

        const auto value = expression();
        if (at(":=")) return assignment(start, value, {});
        return add("expression-statement", start, {value});
    }

    sh_id local_body() {
        const auto start = begin();
        Children locals;
        while (eat("var") || (peek().kind == TokenKind::word && (at(":", 1) || at(",", 1)))) {
            const auto local_start = begin();
            Children parts{typed_names()};
            if (eat(":=")) parts.push_back(expression());
            expect(";");
            locals.push_back(add("local", local_start, std::move(parts)));
        }
        const auto declarations = add("locals", start, std::move(locals));
        return add("body", start, {declarations, compound()});
    }
    sh_id routine() {
        const auto start = begin();
        std::string mode = "sync";
        if (any({"async", "generator", "actor", "native"})) mode = tokens_[pos_++].text;
        const bool procedure = eat("procedure");
        if (!procedure) expect("function");
        Children parts{name(), parameters()};
        if (!procedure) {
            expect(":");
            const auto result_start = begin();
            parts.push_back(add("result", result_start, {type()}));
        }
        if (mode == "generator" || at("yields")) {
            const auto yield_start = begin();
            expect("yields");
            parts.push_back(add("yields", yield_start, {type()}));
        }
        if (eat("captures")) {
            const auto capture_start = tokens_[pos_ - 1].begin;
            const std::string capture_mode = eat("shared") ? "shared" : eat("mut") ? "mut" : "once";
            parts.push_back(add("captures", capture_start, {parameters()}, capture_mode));
        }
        expect(";");
        if (mode != "native") {
            if (eat("forward")) {
                const auto forward_start = tokens_[pos_ - 1].begin;
                expect(";");
                parts.push_back(add("forward", forward_start));
            } else {
                parts.push_back(local_body());
                expect(";");
            }
        }
        return add(procedure ? "procedure" : "function", start, std::move(parts), mode);
    }
    sh_id intrinsic() {
        const auto start = begin();
        expect("intrinsic");
        Children parts{name(), parameters()};
        const auto results_start = begin();
        Children results;
        if (eat(":")) {
            if (eat("(")) {
                if (!eat(")")) {
                    do { results.push_back(type()); } while (eat(","));
                    expect(")");
                }
            } else results.push_back(type());
        }
        parts.push_back(add("results", results_start, std::move(results)));
        expect("=");
        parts.push_back(string());
        const auto operands_start = begin();
        expect("(");
        Children operands;
        if (!eat(")")) {
            do { operands.push_back(peek().kind == TokenKind::decimal ? number() : type()); } while (eat(","));
            expect(")");
        }
        parts.push_back(add("operands", operands_start, std::move(operands)));
        expect(";");
        return add("intrinsic", start, std::move(parts));
    }
    sh_id witness() {
        const auto start = begin();
        expect("witness");
        const auto id = name();
        expect("=");
        expect("(");
        const auto methods = names();
        expect(")");
        expect(";");
        return add("witness", start, {id, methods});
    }
    sh_id storage() {
        const auto start = begin();
        const auto mode = tokens_[pos_++].text;
        const auto id = name();
        expect(":");
        Children parts{id, type()};
        if (eat("=")) parts.push_back(declaration_literal(false));
        expect(";");
        return add("storage", start, std::move(parts), mode);
    }
    sh_id constant() {
        const auto start = begin();
        Children parts{name()};
        if (eat(":")) {
            const auto type_start = begin();
            parts.push_back(add("declared-type", type_start, {type()}));
        }
        expect("=");
        parts.push_back(declaration_literal(true));
        expect(";");
        return add("constant", start, std::move(parts));
    }
    sh_id type_declaration() {
        const auto start = begin();
        const auto id = name();
        expect("=");
        const bool recursive = eat("recursive");
        const auto spec = type();
        expect(";");
        return add("type-declaration", start, {id, spec}, recursive ? "recursive" : "");
    }

public:
    Parser(sh_context* ctx, View source) : ctx_(ctx), tokens_(scan(source)) {}
    void run() {
        const auto start = begin();
        const bool async = eat("async");
        expect("program");
        Children parts{name()};
        if (eat(":")) {
            const auto result_start = begin();
            parts.push_back(add("result", result_start, {type()}));
        }
        expect(";");

        const auto declarations_start = begin();
        Children declarations;
        while (!any({"begin", "var"})) {
            if (eat("type")) {
                do { declarations.push_back(type_declaration()); }
                while (peek().kind == TokenKind::word && at("=", 1));
            } else if (eat("const")) {
                do { declarations.push_back(constant()); }
                while (peek().kind == TokenKind::word && (at("=", 1) || at(":", 1)));
            } else if (any({"global", "threadvar", "taskvar"})) declarations.push_back(storage());
            else if (at("intrinsic")) declarations.push_back(intrinsic());
            else if (at("witness")) declarations.push_back(witness());
            else if (any({"async", "generator", "actor", "native", "function", "procedure"}))
                declarations.push_back(routine());
            else error("expected declaration or main block");
        }
        parts.push_back(add("declarations", declarations_start, std::move(declarations)));
        parts.push_back(local_body());
        expect(".");
        if (peek().kind != TokenKind::eof) error("trailing source");
        const auto root = add("program", start, std::move(parts), async ? "async" : "sync");
        if (!sh_set_root(ctx_, SH_AST, root)) throw std::runtime_error(sh_error(ctx_));
    }
};

void report(sh_context* ctx, const SyntaxError& error) {
    std::size_t begin = 0, end = 0, line = 0;
    const char* file = nullptr;
    const bool mapped = sh_source_span(ctx, error.begin, error.end, &begin, &end);
    sh_location(ctx, error.begin, &file, &line);
    if (mapped && !error.insertion.empty()) {
        std::size_t edit_begin, edit_end;
        if (sh_source_span(ctx, error.insertion_offset, error.insertion_offset, &edit_begin, &edit_end)) {
            const sh_diag_edit edit{edit_begin, edit_end, error.insertion.data(), error.insertion.size()};
            const sh_diag_fix fix{"Insert the missing delimiter", &edit, 1,
                                  error.machine_applicable ? SH_DIAG_MACHINE_APPLICABLE : SH_DIAG_MAYBE_INCORRECT};
            sh_diag_details details{};
            details.fixes = &fix;
            details.fix_count = 1;
            if (sh_diag_report_details(ctx, error.code, error.what(), 1, begin, end, file, line, &details))
                return;
        }
    }
    sh_diag_report(ctx, error.code, error.what(), mapped, begin, end, file, line);
}

} // namespace

bool install_syntax(sh_context* ctx) {
    const sh_diag_descriptor descriptors[] = {
        {expected_code, "Expected Pascal-P8 syntax", "syntax", nullptr, SH_DIAG_ERROR},
        {lexical_code, "Invalid Pascal-P8 token", "syntax", nullptr, SH_DIAG_ERROR},
        {limit_code, "Pascal-P8 syntax limit exceeded", "syntax", nullptr, SH_DIAG_ERROR},
    };
    for (const auto& descriptor : descriptors) {
        sh_diag_descriptor existing{};
        if (!sh_diag_catalog_find(ctx, descriptor.code, &existing) && !sh_diag_register(ctx, &descriptor))
            return false;
    }
    return sh_register(ctx, SH_LANGUAGE, syntax_language, parse_syntax, nullptr) != 0;
}

int parse_syntax(sh_context* ctx, const sh_request* request, void*) {
    try {
        Parser(ctx, View(request->data ? static_cast<const char*>(request->data) : "", request->size)).run();
        return 1;
    } catch (const SyntaxError& error) {
        report(ctx, error);
        return sh_fail(ctx, error.what());
    } catch (const std::exception& error) {
        return sh_fail(ctx, error.what());
    } catch (...) {
        return sh_fail(ctx, "unknown Pascal-P8 parser failure");
    }
}

} // namespace pascalp8::detail
