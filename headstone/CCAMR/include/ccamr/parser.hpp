#pragma once
/// @file parser.hpp
/// @implstring Recursive-descent parser for the Lua 5.4 grammar, with Lua's own
/// precedence/associativity table (including right-associative `^` and `..`),
/// extended with optional declaration type hints and the `->` expression operator,
/// precise `unexpected symbol near 'X'` / `'<token>' expected near 'Y'`
/// diagnostics carrying spans, and `Limits`-bounded recursion, expression
/// height and node counts.
/// Parsing is purely syntactic: no name resolution, no builtin knowledge, no
/// `_ENV` handling and no multi-return adjustment (the tree records where
/// adjustment applies). `validate_labels`/`check_labels` implement Lua's label
/// visibility, duplicate-label, jump-into-local-scope and break-outside-loop
/// rules as a separate structured pass; `parse` runs it and throws the first
/// violation as an `ErrorCategory::syntax` error, like upstream's parser.
/// CCAMR directives are collected in source order without contributing Lua
/// grammar tokens, statements or expressions. After parsing, each directive is
/// associated by span with the innermost statement that contains it or the
/// nearest statement that follows it (`Directive::statement_span`), so the
/// `meta` macro layer can locate the declaration a directive annotates. Hosts
/// can also read a leading directive without parsing the rest of the chunk.
#include "ast.hpp"
#include "diagnostic.hpp"
#include "lexer.hpp"
#include "number.hpp"
#include "source.hpp"
#include <algorithm>
#include <cstddef>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ccamr {

// ---------------------------------------------------------------------------
// Label/scope validation (Lua's `goto` rules), separated from parsing so it can
// be re-run by verifiers and reported structurally.
// ---------------------------------------------------------------------------

/// One violation of Lua's label/break rules.
struct LabelIssue {
    Span span;
    std::string message;
    /// Offending label name, or "break" for a break-outside-loop issue.
    std::string label;
    std::size_t reported_line = 0;
};

struct LabelCheck {
    std::vector<LabelIssue> issues;
    bool ok() const noexcept { return issues.empty(); }
};

namespace parser_detail {

/// Which token spellings are "block followers" (they end a block).
inline bool is_block_follow(TokenKind kind) noexcept {
    return kind == TokenKind::end || kind == TokenKind::kw_end || kind == TokenKind::kw_else ||
           kind == TokenKind::kw_elseif || kind == TokenKind::kw_until;
}

/// `true` when the statement does not declare a local, call anything or create
/// a new scope, so Lua's "label at end of block" rule skips over it.
inline bool is_noop_statement(const Stmt& stmt) noexcept {
    return stmt.kind() == StmtKind::empty || stmt.kind() == StmtKind::label;
}

/// Block identity used to decide which labels a `goto` can see.
struct ScopePath {
    std::vector<std::size_t> ids;

    bool is_prefix_of(const ScopePath& other) const noexcept {
        if (ids.size() > other.ids.size()) return false;
        for (std::size_t i = 0; i < ids.size(); ++i)
            if (ids[i] != other.ids[i]) return false;
        return true;
    }
};

struct LabelRecord {
    std::string name;
    Span span;
    ScopePath path;
    std::size_t active_locals = 0;
    std::size_t line = 0;
    std::size_t reported_line = 0;
};

struct GotoRecord {
    std::string name;
    Span span;
    ScopePath path;
    std::size_t active_locals = 0;
    std::size_t line = 0;
};

/// A persistent chain of active declarations. The root at index zero denotes
/// an empty scope. Distinct scopes can have the same number of live locals.
struct LocalScope {
    std::string name;
    std::size_t parent = 0;
    std::size_t depth = 0;
};

/// Labels and gotos of one function body, plus its local declarations.
struct FunctionScopes {
    std::vector<LabelRecord> labels;
    std::vector<GotoRecord> gotos;
    std::vector<LocalScope> locals{LocalScope{}};
};

}  // namespace parser_detail

namespace parser_detail {

/// Collect every statement span in `block`, including nested function and
/// control-flow bodies, in source order.
inline void collect_statement_spans(const Block& block, std::vector<Span>& out) {
    for (const StmtPtr& stmt : block.statements) {
        if (!stmt) continue;
        out.push_back(stmt->span);
        switch (stmt->kind()) {
        case StmtKind::do_:
            if (const auto* node = stmt->get<DoStmt>()) collect_statement_spans(node->body, out);
            break;
        case StmtKind::while_:
            if (const auto* node = stmt->get<WhileStmt>()) collect_statement_spans(node->body, out);
            break;
        case StmtKind::repeat:
            if (const auto* node = stmt->get<RepeatStmt>()) collect_statement_spans(node->body, out);
            break;
        case StmtKind::if_:
            if (const auto* node = stmt->get<IfStmt>()) {
                for (const IfClause& clause : node->clauses)
                    collect_statement_spans(clause.body, out);
                if (node->else_body) collect_statement_spans(*node->else_body, out);
            }
            break;
        case StmtKind::numeric_for:
            if (const auto* node = stmt->get<NumericForStmt>())
                collect_statement_spans(node->body, out);
            break;
        case StmtKind::generic_for:
            if (const auto* node = stmt->get<GenericForStmt>())
                collect_statement_spans(node->body, out);
            break;
        case StmtKind::function_decl:
            if (const auto* node = stmt->get<FunctionDeclStmt>())
                if (node->function) collect_statement_spans(node->function->body, out);
            break;
        case StmtKind::local_function:
            if (const auto* node = stmt->get<LocalFunctionStmt>())
                if (node->function) collect_statement_spans(node->function->body, out);
            break;
        default:
            break;
        }
    }
}

/// Associate every directive with the innermost statement that contains it, or
/// else with the nearest statement that follows it. Span-based so it is
/// independent of parser lookahead: a directive consumed while scanning for a
/// binary operator still belongs to the declaration it precedes. A directive
/// that trails every statement (for example at end of chunk) stays unassociated.
inline void associate_directives(const Block& body, std::vector<Directive>& directives) {
    std::vector<Span> spans;
    collect_statement_spans(body, spans);
    for (Directive& directive : directives) {
        const Span* containing = nullptr;
        for (const Span& span : spans) {
            if (span.begin.offset <= directive.span.begin.offset &&
                directive.span.end.offset <= span.end.offset &&
                (containing == nullptr || span.begin.offset > containing->begin.offset))
                containing = &span;
        }
        if (containing != nullptr) {
            directive.statement_span = *containing;
            directive.has_statement = true;
            continue;
        }
        const Span* following = nullptr;
        for (const Span& span : spans) {
            if (span.begin.offset >= directive.span.end.offset &&
                (following == nullptr || span.begin.offset < following->begin.offset))
                following = &span;
        }
        if (following != nullptr) {
            directive.statement_span = *following;
            directive.has_statement = true;
        }
    }
}

}  // namespace parser_detail

/// Structured check of every function body in a chunk. Issues are produced in a
/// deterministic traversal order: label/break issues in source order, then
/// unresolved-goto issues for each function.
LabelCheck validate_labels(const Chunk& chunk);

/// Throwing form: raises the first issue as `ErrorCategory::syntax`.
inline void check_labels(const Chunk& chunk) {
    const LabelCheck result = validate_labels(chunk);
    if (!result.ok()) {
        const auto& issue = result.issues.front();
        Error error(issue.span, issue.message, ErrorCategory::syntax);
        throw error.with_reported_line(issue.reported_line);
    }
}

// ---------------------------------------------------------------------------
// Parser
// ---------------------------------------------------------------------------

/// Bounded recursive-descent parser. One instance scans source and keeps
/// tokens alive while building the tree. The result owns everything it needs.
class Parser {
public:
    Parser(std::string_view source, Limits limits = {})
        : limits_(limits), source_(checked_source(source, limits)), lexer_(*source_, limits) {
        vararg_.push_back(true);  // the main chunk is variadic
    }

    Chunk parse() {
        Chunk chunk;
        chunk.body = block();
        // Lua's mainfunc ends with `checknext(ls, TK_EOS)`: a statement after a
        // top-level `return` is reported as `'<eof>' expected near 'X'`.
        if (!check(TokenKind::end)) expected(TokenKind::end, peek());
        chunk.span = chunk.body.span;
        chunk.directives = std::move(directives_);
        parser_detail::associate_directives(chunk.body, chunk.directives);
        check_labels(chunk);
        return chunk;
    }

    /// Read a directive at byte zero without parsing the rest of the chunk.
    static std::optional<Directive> leading_directive(std::string_view source, Limits limits = {}) {
        Parser parser(source, limits);
        Token token = parser.lexer_.next();
        if (token.kind != TokenKind::directive_open || token.span.begin.offset != 0)
            return std::nullopt;
        return parser.read_directive(token.span.begin);
    }

private:
    static std::shared_ptr<const std::string> checked_source(std::string_view source, Limits limits) {
        // Check before taking ownership; the public Parser can outlive its input.
        lexer_detail::Lexer::check_source_size(source, limits);
        return std::make_shared<const std::string>(source);
    }

    // -- token helpers ------------------------------------------------------

    const Token& peek(std::size_t ahead = 0) {
        const std::size_t at = pos_ + ahead;
        while (at >= tokens_.size() &&
               (tokens_.empty() || tokens_.back().kind != TokenKind::end)) {
            Token token = lexer_.next();
            if (token.kind == TokenKind::directive_open)
                directives_.push_back(read_directive(token.span.begin));
            else
                tokens_.push_back(std::move(token));
        }
        return tokens_[at < tokens_.size() ? at : tokens_.size() - 1];
    }
    const Token& advance() {
        const Token& token = peek();
        if (token.kind != TokenKind::end) ++pos_;
        return token;
    }
    bool check(TokenKind kind) { return peek().kind == kind; }
    bool take(TokenKind kind) {
        if (!check(kind)) return false;
        advance();
        return true;
    }
    Position previous_end() {
        return pos_ == 0 ? peek().span.begin : tokens_[pos_ - 1].span.end;
    }

    /// Lua's `txtToken`: the spelling used after `near`. Symbols, keywords, names
    /// and numerals are quoted; `<eof>` is bare, exactly as upstream prints it.
    /// String tokens use the scanner's decoded bytes and original delimiters.
    static std::string near_text(const Token& token) {
        switch (token.kind) {
        case TokenKind::end: return "<eof>";
        case TokenKind::name:
        case TokenKind::number: return "'" + token.text + "'";
        case TokenKind::string: {
            std::string spelling;
            if (token.string_quote == '[') {
                const std::string equals(token.bracket_level, '=');
                spelling = "[" + equals + "[" + token.text + "]" + equals + "]";
            } else {
                const char quote = token.string_quote == '\0' ? '"' : token.string_quote;
                spelling = quote + token.text + quote;
            }
            return std::string("'") + spelling.c_str() + "'";
        }
        default:
            return "'" + (token.text.empty() ? std::string(to_string(token.kind)) : token.text) + "'";
        }
    }

    /// How a *wanted* token is named in `... expected`: `<eof>`, `<name>`,
    /// `<string>` and `<number>` are bare, everything else is quoted.
    static std::string token_spelling(TokenKind kind) {
        switch (kind) {
        case TokenKind::end: return "<eof>";
        case TokenKind::name: return "<name>";
        case TokenKind::string: return "<string>";
        case TokenKind::number: return "<number>";
        default: return std::string("'") + to_string(kind) + "'";
        }
    }

    /// `<wanted> expected near <found>`, with Lua's own quoting.
    [[noreturn]] void expected(TokenKind wanted, const Token& found) const {
        syntax_error(found, token_spelling(wanted) + " expected");
    }

    const Token& expect(TokenKind wanted) {
        if (!check(wanted)) expected(wanted, peek());
        return advance();
    }

    const Token& expect_match(TokenKind wanted, TokenKind opener, std::size_t opener_line) {
        const Token& found = peek();
        if (found.kind != wanted && found.span.end.line != opener_line)
            syntax_error(found, token_spelling(wanted) + " expected (to close " +
                                token_spelling(opener) + " at line " + std::to_string(opener_line) + ")");
        return expect(wanted);
    }

    /// `unexpected symbol near X`
    [[noreturn]] void unexpected(const Token& token) const {
        syntax_error(token, "unexpected symbol");
    }

    [[noreturn]] void syntax_error(const Token& token, const std::string& message) const {
        Error error(token.span, message + " near " + near_text(token), ErrorCategory::syntax);
        throw error.with_reported_line(token.span.end.line);
    }

    [[noreturn]] void limit_error(const Token& token, const std::string& message) const {
        throw Error(token.span, message, ErrorCategory::limit);
    }

    // -- directives ---------------------------------------------------------

    // Read raw tokens so a second opener inside a directive is a syntax error,
    // and ordinary parser lookahead only sees the surrounding Lua code.
    Token expect_directive_token(TokenKind kind) {
        Token token = lexer_.next();
        if (token.kind != kind) expected(kind, token);
        return token;
    }

    /// A directive may carry a string or a name list with a trailing string.
    Directive read_directive(Position begin) {
        Directive directive;
        directive.name = expect_directive_token(TokenKind::name).text;
        Token token = lexer_.next();
        if (token.kind == TokenKind::hash) {
            directive.target = expect_directive_token(TokenKind::name).text;
            token = lexer_.next();
        }
        if (token.kind == TokenKind::colon) {
            token = lexer_.next();
            if (token.kind == TokenKind::string) {
                directive.value = std::move(token.text);
            } else {
                if (token.kind != TokenKind::lparen) expected(TokenKind::lparen, token);
                token = lexer_.next();
                if (token.kind != TokenKind::rparen) {
                    for (;;) {
                        if (token.kind != TokenKind::name) expected(TokenKind::name, token);
                        directive.params.push_back(std::move(token.text));
                        token = lexer_.next();
                        if (token.kind != TokenKind::comma) break;
                        token = lexer_.next();
                        if (token.kind == TokenKind::string) {
                            directive.value = std::move(token.text);
                            token = lexer_.next();
                            break;
                        }
                    }
                    if (token.kind != TokenKind::rparen) expected(TokenKind::rparen, token);
                }
            }
            token = lexer_.next();
        }
        if (token.kind != TokenKind::rbrace) expected(TokenKind::rbrace, token);
        directive.span = Span{begin, token.span.end};
        return directive;
    }

    // -- bounds -------------------------------------------------------------

    void enter(const Token& token) {
        ++depth_;
        if (depth_ > limits_.nesting)
            limit_error(token, "syntax nesting limit exceeded (" + std::to_string(limits_.nesting) +
                                   " levels)");
    }
    void leave() noexcept { --depth_; }

    void count_node(const Token& token) {
        ++nodes_;
        if (nodes_ > limits_.tokens)
            limit_error(token, "syntax node limit exceeded (" + std::to_string(limits_.tokens) +
                                   " nodes/tokens)");
    }

    void count_local(const Token& token, std::size_t how_many = 1) {
        if (locals_ + how_many > limits_.locals)
            limit_error(token, "local declaration limit exceeded (" +
                                   std::to_string(limits_.locals) + " per chunk)");
        locals_ += how_many;
    }

    // -- grammar: chunks and blocks ----------------------------------------

    Block block() {
        Block result;
        result.span.begin = peek().span.begin;
        result.span.end = result.span.begin;
        enter(peek());
        while (!parser_detail::is_block_follow(peek().kind)) {
            if (check(TokenKind::kw_return)) {
                result.statements.push_back(return_statement());
                break;  // 'return' must be the last statement of the block
            }
            result.statements.push_back(statement());
        }
        leave();
        result.span.end = previous_end();
        result.closing_line = peek().span.end.line;
        return result;
    }

    template <class Payload>
    StmtPtr make_statement(Span span, Payload payload) {
        auto stmt = std::make_unique<Stmt>();
        stmt->span = span;
        stmt->node = std::move(payload);
        return stmt;
    }

    StmtPtr statement() {
        const Token& token = peek();
        count_node(token);
        switch (token.kind) {
        case TokenKind::semicolon: {
            const Token semi = advance();
            return make_statement(semi.span, EmptyStmt{});
        }
        case TokenKind::dcolon: return label_statement();
        case TokenKind::kw_break: {
            const Token kw = advance();
            return make_statement(kw.span, BreakStmt{});
        }
        case TokenKind::kw_goto: return goto_statement();
        case TokenKind::kw_do: return do_statement();
        case TokenKind::kw_while: return while_statement();
        case TokenKind::kw_repeat: return repeat_statement();
        case TokenKind::kw_if: return if_statement();
        case TokenKind::kw_for: return for_statement();
        case TokenKind::kw_function: return function_statement();
        case TokenKind::kw_local: return local_statement();
        default: return expression_statement();
        }
    }

    Span span_from(Position begin) { return Span{begin, previous_end()}; }

    // -- grammar: type annotations -----------------------------------------

    struct ParsedType {
        TypeTerm term;
        std::size_t height = 1;
    };

    static int type_priority(TokenKind kind) noexcept {
        switch (kind) {
        case TokenKind::arrow: return 1;
        case TokenKind::pipe: return 2;
        case TokenKind::amp: return 3;
        default: return 0;
        }
    }

    ParsedType type_expression(int limit) {
        const Token& start = peek();
        enter(start);
        ParsedType left;
        if (take(TokenKind::lparen)) {
            left = type_expression(0);
            expect_match(TokenKind::rparen, TokenKind::lparen, start.span.begin.line);
            left.term.span = span_from(start.span.begin);
        } else {
            if (!check(TokenKind::name)) syntax_error(start, "type name or '(' expected");
            advance();
            count_node(start);
            left.term = TypeTerm{TypeTerm::Kind::name, start.text, {}, start.span};
        }
        while (type_priority(peek().kind) > limit) {
            const Token& op = advance();
            count_node(op);
            const bool arrow = op.kind == TokenKind::arrow;
            ParsedType right = type_expression(type_priority(op.kind) - (arrow ? 1 : 0));
            const auto height = std::max(left.height, right.height) + 1;
            // Left-associative chains also need a bound on the resulting tree.
            if (height > limits_.nesting)
                limit_error(op, "type annotation nesting limit exceeded (" +
                                    std::to_string(limits_.nesting) + " levels)");
            TypeTerm term;
            switch (op.kind) {
            case TokenKind::arrow: term.kind = TypeTerm::Kind::arrow; break;
            case TokenKind::pipe: term.kind = TypeTerm::Kind::union_; break;
            default: term.kind = TypeTerm::Kind::intersection; break;
            }
            term.span = Span{left.term.span.begin, right.term.span.end};
            term.children.push_back(std::move(left.term));
            term.children.push_back(std::move(right.term));
            left = ParsedType{std::move(term), height};
        }
        leave();
        return left;
    }

    std::optional<TypeTerm> optional_type_hint() {
        if (!take(TokenKind::colon)) return std::nullopt;
        return type_expression(0).term;
    }

    // -- grammar: statements ------------------------------------------------

    StmtPtr label_statement() {
        const Position begin = peek().span.begin;
        advance();  // '::'
        const Token name = expect(TokenKind::name);
        expect(TokenKind::dcolon);
        LabelStmt label;
        label.name = name.text;
        return make_statement(span_from(begin), std::move(label));
    }

    StmtPtr goto_statement() {
        const Position begin = peek().span.begin;
        advance();  // 'goto'
        const Token name = expect(TokenKind::name);
        GotoStmt jump;
        jump.label = name.text;
        jump.label_span = name.span;
        return make_statement(span_from(begin), std::move(jump));
    }

    StmtPtr do_statement() {
        const Position begin = peek().span.begin;
        advance();  // 'do'
        DoStmt node;
        node.body = block();
        expect_match(TokenKind::kw_end, TokenKind::kw_do, begin.line);
        return make_statement(span_from(begin), std::move(node));
    }

    StmtPtr while_statement() {
        const Position begin = peek().span.begin;
        advance();  // 'while'
        enter(peek());
        WhileStmt node;
        node.cond = expression();
        expect(TokenKind::kw_do);
        node.body = block();
        leave();
        expect_match(TokenKind::kw_end, TokenKind::kw_while, begin.line);
        return make_statement(span_from(begin), std::move(node));
    }

    StmtPtr repeat_statement() {
        const Position begin = peek().span.begin;
        advance();  // 'repeat'
        enter(peek());
        RepeatStmt node;
        node.body = block();
        expect_match(TokenKind::kw_until, TokenKind::kw_repeat, begin.line);
        node.cond = expression();
        leave();
        return make_statement(span_from(begin), std::move(node));
    }

    StmtPtr if_statement() {
        const Position begin = peek().span.begin;
        IfStmt node;
        advance();  // 'if'
        for (;;) {
            const Position clause_begin = previous_end();
            enter(peek());
            IfClause clause;
            clause.cond = expression();
            clause.then_span = expect(TokenKind::kw_then).span;
            clause.body = block();
            leave();
            clause.span = span_from(clause_begin);
            node.clauses.push_back(std::move(clause));
            if (!take(TokenKind::kw_elseif)) break;
        }
        if (take(TokenKind::kw_else)) {
            node.else_body = std::make_unique<Block>(block());
        }
        expect_match(TokenKind::kw_end, TokenKind::kw_if, begin.line);
        return make_statement(span_from(begin), std::move(node));
    }

    StmtPtr for_statement() {
        const Position begin = peek().span.begin;
        advance();  // 'for'
        enter(peek());
        const Token first = expect(TokenKind::name);
        auto first_type_hint = optional_type_hint();
        StmtPtr result;
        if (take(TokenKind::assign)) {
            NumericForStmt node;
            node.var = first.text;
            node.var_span = first.span;
            node.type_hint = std::move(first_type_hint);
            count_local(first);
            node.init = expression();
            expect(TokenKind::comma);
            node.limit = expression();
            if (take(TokenKind::comma)) node.step = expression();
            node.do_span = expect(TokenKind::kw_do).span;
            node.body = block();
            expect_match(TokenKind::kw_end, TokenKind::kw_for, begin.line);
            result = make_statement(span_from(begin), std::move(node));
        } else {
            GenericForStmt node;
            LocalDecl name;
            name.name = first.text;
            name.span = first.span;
            name.type_hint = std::move(first_type_hint);
            node.names.push_back(std::move(name));
            while (take(TokenKind::comma)) {
                const Token extra = expect(TokenKind::name);
                LocalDecl more;
                more.name = extra.text;
                more.span = extra.span;
                more.type_hint = optional_type_hint();
                node.names.push_back(std::move(more));
            }
            count_local(first, node.names.size());
            if (!take(TokenKind::kw_in)) {
                // Lua: "'=' or 'in' expected near '<'".
                syntax_error(peek(), "'=' or 'in' expected");
            }
            node.values = expression_list();
            expect(TokenKind::kw_do);
            node.body = block();
            expect_match(TokenKind::kw_end, TokenKind::kw_for, begin.line);
            result = make_statement(span_from(begin), std::move(node));
        }
        leave();
        return result;
    }

    /// `local a, b <const>, c <close> = e1, e2`
    StmtPtr local_statement() {
        const Position begin = peek().span.begin;
        advance();  // 'local'
        if (take(TokenKind::kw_function)) {
            const Token name = expect(TokenKind::name);
            count_local(name);
            LocalFunctionStmt node;
            node.name = name.text;
            node.name_span = name.span;
            node.function = function_body(false, peek().span.begin.line);
            return make_statement(span_from(begin), std::move(node));
        }
        LocalStmt node;
        bool saw_close = false;
        do {
            const Token name = expect(TokenKind::name);
            count_local(name);
            LocalDecl decl;
            decl.name = name.text;
            decl.span = name.span;
            decl.type_hint = optional_type_hint();
            if (check(TokenKind::lt)) {
                const Token open = advance();  // '<'
                (void)open;
                const Token attr = expect(TokenKind::name);
                const Token close = expect(TokenKind::gt);
                decl.attr_span = Span{open.span.begin, close.span.end};
                if (attr.text == "const") {
                    decl.attr = LocalAttr::const_;
                } else if (attr.text == "close") {
                    decl.attr = LocalAttr::close;
                    if (saw_close) {
                        Error error(decl.span, "multiple to-be-closed variables in local list",
                                    ErrorCategory::syntax);
                        throw error.with_reported_line(peek().span.end.line);
                    }
                    saw_close = true;
                } else {
                    Error error(attr.span, "unknown attribute '" + attr.text + "'",
                                ErrorCategory::syntax);
                    throw error.with_reported_line(peek().span.end.line);
                }
                if (!decl.type_hint) decl.type_hint = optional_type_hint();
            }
            node.names.push_back(std::move(decl));
        } while (take(TokenKind::comma));
        if (take(TokenKind::assign)) node.values = expression_list();
        return make_statement(span_from(begin), std::move(node));
    }

    /// `function a.b.c:m(...) ... end`
    StmtPtr function_statement() {
        const Position begin = peek().span.begin;
        advance();  // 'function'
        FunctionDeclStmt node;
        Token name = expect(TokenKind::name);
        node.path.push_back(name.text);
        node.path_spans.push_back(name.span);
        while (take(TokenKind::dot)) {
            name = expect(TokenKind::name);
            node.path.push_back(name.text);
            node.path_spans.push_back(name.span);
        }
        bool method = false;
        if (take(TokenKind::colon)) {
            name = expect(TokenKind::name);
            node.method = name.text;
            node.method_span = name.span;
            node.has_method = true;
            method = true;
        }
        node.function = function_body(method, begin.line);
        return make_statement(span_from(begin), std::move(node));
    }

    StmtPtr return_statement() {
        const Position begin = peek().span.begin;
        advance();  // 'return'
        ReturnStmt node;
        if (!parser_detail::is_block_follow(peek().kind) && !check(TokenKind::semicolon))
            node.values = expression_list();
        take(TokenKind::semicolon);  // at most one ';', as in Lua's retstat
        return make_statement(span_from(begin), std::move(node));
    }

    /// An expression statement: either an assignment (`varlist = explist`) or a
    /// call used for its effect.
    StmtPtr expression_statement() {
        const Position begin = peek().span.begin;
        ExprPtr first = suffixed_expression();
        if (check(TokenKind::assign) || check(TokenKind::comma)) {
            AssignStmt node;
            node.targets.push_back(std::move(first));
            for (;;) {
                const auto& target = node.targets.back();
                if (target->kind() != ExprKind::name && target->kind() != ExprKind::index)
                    syntax_error(peek(), "syntax error");
                node.target_follow_lines.push_back(peek().span.end.line);
                if (!take(TokenKind::comma)) break;
                node.targets.push_back(suffixed_expression());
            }
            expect(TokenKind::assign);
            node.values = expression_list();
            return make_statement(span_from(begin), std::move(node));
        }
        if (first->kind() != ExprKind::call && first->kind() != ExprKind::method_call)
            syntax_error(peek(), "syntax error");
        CallStmt node;
        node.call = std::move(first);
        return make_statement(span_from(begin), std::move(node));
    }

    // -- grammar: expressions ----------------------------------------------

    /// Binary operator priorities from Lua 5.4, with arrow below `or`:
    /// `left` gates continuation, `right` bounds the right operand (so a
    /// right-associative operator has right < left). -1 means "not an operator".
    static int left_priority(TokenKind kind) noexcept {
        switch (kind) {
        case TokenKind::arrow: return 0;
        case TokenKind::kw_or: return 1;
        case TokenKind::kw_and: return 2;
        case TokenKind::lt:
        case TokenKind::gt:
        case TokenKind::le:
        case TokenKind::ge:
        case TokenKind::ne:
        case TokenKind::eq: return 3;
        case TokenKind::pipe: return 4;
        case TokenKind::tilde: return 5;
        case TokenKind::amp: return 6;
        case TokenKind::shl:
        case TokenKind::shr: return 7;
        case TokenKind::concat: return 9;
        case TokenKind::plus:
        case TokenKind::minus: return 10;
        case TokenKind::star:
        case TokenKind::slash:
        case TokenKind::dslash:
        case TokenKind::percent: return 11;
        case TokenKind::caret: return 14;
        default: return -1;
        }
    }

    static int right_priority(TokenKind kind) noexcept {
        switch (kind) {
        case TokenKind::arrow: return -1;
        case TokenKind::concat: return 8;
        case TokenKind::caret: return 13;
        default: return left_priority(kind);
        }
    }

    /// Lua's `UNARY_PRIORITY`, below `^` (14) and above `*` (11).
    static constexpr int unary_priority = 12;

    static bool is_unary(TokenKind kind) noexcept {
        return kind == TokenKind::kw_not || kind == TokenKind::hash || kind == TokenKind::minus ||
               kind == TokenKind::tilde;
    }

    ExprPtr expression() { return sub_expression(-1); }

    std::vector<ExprPtr> expression_list() {
        std::vector<ExprPtr> values;
        values.push_back(expression());
        while (take(TokenKind::comma)) values.push_back(expression());
        return values;
    }

    ExprPtr sub_expression(int limit) {
        const Token& start = peek();
        enter(start);
        ExprPtr left;
        if (is_unary(start.kind)) {
            const Token op = advance();
            UnaryExpr node;
            node.op = op.kind;
            node.operator_position = op.span.begin;
            node.operand = sub_expression(unary_priority);
            const Span span{op.span.begin, node.operand->span.end};
            const auto height = node.operand->height + 1;
            left = make_expression(span, std::move(node), height);
            count_node(op);
        } else {
            left = simple_expression();
        }
        while (left_priority(peek().kind) > limit) {
            const Token op = advance();
            count_node(op);
            BinaryExpr node;
            node.op = op.kind;
            node.operator_position = op.span.begin;
            node.lhs = std::move(left);
            node.rhs = sub_expression(right_priority(op.kind));
            const Span span{node.lhs->span.begin, node.rhs->span.end};
            const auto height = std::max(node.lhs->height, node.rhs->height) + 1;
            left = make_expression(span, std::move(node), height);
        }
        leave();
        return left;
    }

    ExprPtr simple_expression() {
        const Token token = peek();
        count_node(token);
        switch (token.kind) {
        case TokenKind::kw_nil: {
            advance();
            return make_expression(token.span, NilLit{});
        }
        case TokenKind::kw_true:
        case TokenKind::kw_false: {
            advance();
            BoolLit literal;
            literal.value = token.kind == TokenKind::kw_true;
            return make_expression(token.span, literal);
        }
        case TokenKind::number: {
            advance();
            return number_expression(token);
        }
        case TokenKind::string: {
            advance();
            StringLit literal;
            literal.bytes = token.text;
            return make_expression(token.span, std::move(literal));
        }
        case TokenKind::ellipsis: {
            if (!vararg_.back())
                syntax_error(token, "cannot use '...' outside a vararg function");
            advance();
            return make_expression(token.span, VarargExpr{});
        }
        case TokenKind::kw_function: {
            advance();
            FunctionExpr node;
            const auto outer_height = std::exchange(expression_height_, 0);
            node.function = function_body(false, token.span.begin.line);
            const auto height = std::exchange(expression_height_, outer_height) + 1;
            return make_expression(Span{token.span.begin, previous_end()}, std::move(node), height);
        }
        case TokenKind::lbrace: return table_constructor();
        default: return suffixed_expression();
        }
    }

    template <class Payload>
    ExprPtr make_expression(Span span, Payload payload, std::size_t height = 1) {
        // Pratt and suffix loops can produce deep trees without consuming
        // recursive parser calls. Bound their depth before later traversals.
        if (height > limits_.nesting)
            throw Error(span, "expression nesting limit exceeded (" + std::to_string(limits_.nesting) +
                                  " levels)", ErrorCategory::limit);
        expression_height_ = std::max(expression_height_, height);
        auto expr = std::make_unique<Expr>();
        expr->span = span;
        expr->node = std::move(payload);
        expr->height = height;
        return expr;
    }

    static std::size_t call_height(const Expr& callee, const std::vector<ExprPtr>& args) {
        auto height = callee.height;
        for (const auto& arg : args) height = std::max(height, arg->height);
        return height + 1;
    }

    /// Numerals keep their spelling; values come from `number.hpp` so integers,
    /// wrapped hexadecimal integers and correctly rounded floats agree with Lua.
    ExprPtr number_expression(const Token& token) {
        const Number parsed = str2num(token.text);
        if (parsed.is_integer()) {
            IntLit literal;
            literal.value = parsed.integer;
            literal.raw = token.text;
            return make_expression(token.span, std::move(literal));
        }
        if (parsed.is_float()) {
            FloatLit literal;
            literal.value = parsed.real;
            literal.raw = token.text;
            return make_expression(token.span, std::move(literal));
        }
        throw Error(token.span, "malformed number near '" + token.text + "'", ErrorCategory::syntax);
    }

    static bool starts_arguments(TokenKind kind) noexcept {
        return kind == TokenKind::lparen || kind == TokenKind::lbrace || kind == TokenKind::string;
    }

    /// `primaryexp { '.' Name | '[' exp ']' | ':' Name args | args }`
    ExprPtr suffixed_expression() {
        ExprPtr expr = primary_expression();
        for (;;) {
            const Token token = peek();
            switch (token.kind) {
            case TokenKind::dot: {
                advance();
                const Token field = expect(TokenKind::name);
                IndexExpr node;
                node.object = std::move(expr);
                node.key = make_expression(field.span, StringLit{field.text});
                node.dot = true;
                const Span span{node.object->span.begin, field.span.end};
                const auto height = node.object->height + 1;
                expr = make_expression(span, std::move(node), height);
                count_node(token);
                break;
            }
            case TokenKind::lbracket: {
                advance();
                IndexExpr node;
                node.object = std::move(expr);
                node.key = expression();
                const Token close = expect(TokenKind::rbracket);
                const Span span{node.object->span.begin, close.span.end};
                const auto height = std::max(node.object->height, node.key->height) + 1;
                expr = make_expression(span, std::move(node), height);
                count_node(token);
                break;
            }
            case TokenKind::colon: {
                advance();
                const Token method = expect(TokenKind::name);
                MethodCallExpr node;
                node.object = std::move(expr);
                node.method = method.text;
                node.method_span = method.span;
                node.arguments_position = peek().span.begin;
                node.args = call_arguments();
                const Span span{node.object->span.begin, previous_end()};
                const auto height = call_height(*node.object, node.args);
                expr = make_expression(span, std::move(node), height);
                count_node(token);
                break;
            }
            default:
                if (!starts_arguments(token.kind)) return expr;
                {
                    CallExpr node;
                    node.callee = std::move(expr);
                    node.arguments_position = token.span.begin;
                    node.args = call_arguments();
                    const Span span{node.callee->span.begin, previous_end()};
                    const auto height = call_height(*node.callee, node.args);
                    expr = make_expression(span, std::move(node), height);
                    count_node(token);
                }
                break;
            }
        }
    }

    ExprPtr primary_expression() {
        const Token token = peek();
        if (token.kind == TokenKind::name) {
            advance();
            return make_expression(token.span, NameExpr{token.text});
        }
        if (token.kind == TokenKind::lparen) {
            advance();
            ParenExpr node;
            node.inner = expression();
            const Token close = expect_match(TokenKind::rparen, TokenKind::lparen, token.span.begin.line);
            const auto height = node.inner->height + 1;
            return make_expression(Span{token.span.begin, close.span.end}, std::move(node), height);
        }
        unexpected(token);
    }

    /// `args = '(' [explist] ')' | tableconstructor | LiteralString`
    std::vector<ExprPtr> call_arguments() {
        const Token token = peek();
        if (token.kind == TokenKind::lparen) {
            advance();
            std::vector<ExprPtr> args;
            if (!check(TokenKind::rparen)) args = expression_list();
            expect_match(TokenKind::rparen, TokenKind::lparen, token.span.begin.line);
            return args;
        }
        if (token.kind == TokenKind::lbrace) {
            std::vector<ExprPtr> args;
            args.push_back(table_constructor());
            return args;
        }
        if (token.kind == TokenKind::string) {
            advance();
            std::vector<ExprPtr> args;
            StringLit literal;
            literal.bytes = token.text;
            args.push_back(make_expression(token.span, std::move(literal)));
            return args;
        }
        syntax_error(token, "function arguments expected");
    }

    /// `'{' [field {fieldsep field} [fieldsep]] '}'`
    ExprPtr table_constructor() {
        const Token open = expect(TokenKind::lbrace);
        TableExpr node;
        std::size_t child_height = 0;
        while (!check(TokenKind::rbrace)) {
            count_node(peek());
            TableField field;
            field.span.begin = peek().span.begin;
            if (take(TokenKind::lbracket)) {
                field.kind = TableFieldKind::keyed;
                field.key = expression();
                expect(TokenKind::rbracket);
                expect(TokenKind::assign);
                field.value = expression();
            } else if (check(TokenKind::name) && peek(1).kind == TokenKind::assign) {
                const Token name = advance();
                advance();  // '='
                field.kind = TableFieldKind::named;
                field.name = name.text;
                field.name_span = name.span;
                field.value = expression();
            } else {
                field.kind = TableFieldKind::array;
                field.value = expression();
            }
            field.span.end = previous_end();
            if (field.key) child_height = std::max(child_height, field.key->height);
            child_height = std::max(child_height, field.value->height);
            node.fields.push_back(std::move(field));
            if (!take(TokenKind::comma) && !take(TokenKind::semicolon)) break;
        }
        expect_match(TokenKind::rbrace, TokenKind::lbrace, open.span.begin.line);
        return make_expression(Span{open.span.begin, previous_end()}, std::move(node), child_height + 1);
    }

    /// `'(' [parlist] ')' [':' type] block 'end'`
    std::unique_ptr<Function> function_body(bool method, std::size_t line) {
        auto function = std::make_unique<Function>();
        function->method = method;
        const Token open = expect(TokenKind::lparen);
        enter(open);
        if (!check(TokenKind::rparen)) {
            if (take(TokenKind::ellipsis)) {
                function->vararg = true;
            } else {
                for (;;) {
                    if (!check(TokenKind::name))
                        syntax_error(peek(), "<name> or '...' expected");
                    const Token name = advance();
                    count_local(name);
                    Param param;
                    param.name = name.text;
                    param.span = name.span;
                    param.type_hint = optional_type_hint();
                    function->params.push_back(std::move(param));
                    if (!take(TokenKind::comma)) break;
                    if (take(TokenKind::ellipsis)) {
                        function->vararg = true;
                        break;
                    }
                }
            }
        }
        const Token close = expect(TokenKind::rparen);
        function->params_span = Span{open.span.begin, close.span.end};
        function->return_type_hint = optional_type_hint();
        vararg_.push_back(function->vararg);
        function->body = block();
        vararg_.pop_back();
        expect_match(TokenKind::kw_end, TokenKind::kw_function, line);
        function->body.closing_line = peek().span.end.line;
        leave();
        function->span = Span{open.span.begin, previous_end()};
        return function;
    }

    // -- state --------------------------------------------------------------

    Limits limits_;
    std::shared_ptr<const std::string> source_;
    lexer_detail::Lexer lexer_;
    std::deque<Token> tokens_;
    std::vector<Directive> directives_;
    std::size_t pos_ = 0;
    std::size_t depth_ = 0;
    std::size_t expression_height_ = 0;
    std::size_t nodes_ = 0;
    std::size_t locals_ = 0;
    std::vector<bool> vararg_;
};

/// Parse one chunk. Throws `ccamr::Error` (`ErrorCategory::syntax` or `limit`)
/// on malformed input; never returns a partially built tree.
inline Chunk parse(std::string_view source, Limits limits = {}) {
    return Parser(source, limits).parse();
}

/// Additive overload: parse a named source file and attach its name to any
/// diagnostic so callers can render it with `SourceFile::render`.
inline Chunk parse(const SourceFile& file, Limits limits = {}) {
    try {
        return Parser(file.text(), limits).parse();
    } catch (const Error& error) {
        throw Error(error.where(), error.what(), error.category(), file.name());
    }
}

// ---------------------------------------------------------------------------
// Label/scope validation
// ---------------------------------------------------------------------------

namespace parser_detail {

class LabelChecker {
public:
    explicit LabelChecker(LabelCheck& out) : out_(out) {}

    void function(const Block& body) {
        function_closing_line_ = body.closing_line;
        FunctionScopes scopes;
        scopes_ = &scopes;
        active_ = 0;
        loops_ = 0;
        next_scope_ = 1;
        path_.ids.clear();
        path_.ids.push_back(0);
        block(body);
        // Resolve gotos once every label of this function is known.
        for (const auto& jump : scopes.gotos) {
            const LabelRecord* target = find(jump);
            if (target == nullptr) {
                add(jump.span, jump.name,
                    "no visible label '" + jump.name + "' for <goto> at line " +
                        std::to_string(jump.line), body.closing_line);
                continue;
            }
            if (const LocalScope* local = entered_local(jump.active_locals, target->active_locals)) {
                add(jump.span, jump.name,
                    "<goto " + jump.name + "> at line " + std::to_string(jump.line) +
                        " jumps into the scope of local '" + local->name + "'", target->reported_line);
            }
        }
        scopes_ = nullptr;
    }

private:
    void add(Span span, std::string label, std::string message, std::size_t line = 0) {
        out_.issues.push_back(LabelIssue{span, std::move(message), std::move(label), line});
    }

    static std::size_t line_of(Span span) noexcept { return span.begin.line; }

    void declare_local(const std::string& name) {
        scopes_->locals.push_back({name, active_, scopes_->locals[active_].depth + 1});
        active_ = scopes_->locals.size() - 1;
    }

    // Find the first target declaration after the common scope prefix.
    const LocalScope* entered_local(std::size_t from, std::size_t to) const {
        const auto& locals = scopes_->locals;
        const LocalScope* first = nullptr;
        while (from != to) {
            if (locals[from].depth > locals[to].depth) {
                from = locals[from].parent;
            } else {
                first = &locals[to];
                to = first->parent;
            }
        }
        return first;
    }

    /// Innermost visible label with this name, or nullptr.
    const LabelRecord* find(const GotoRecord& jump) const {
        const LabelRecord* best = nullptr;
        for (const auto& label : scopes_->labels) {
            if (label.name != jump.name) continue;
            if (!label.path.is_prefix_of(jump.path)) continue;  // not visible here
            if (best == nullptr || label.path.ids.size() > best->path.ids.size()) best = &label;
        }
        return best;
    }

    void block(const Block& body, bool has_trailing_condition = false) {
        const std::size_t entry_locals = active_;
        const std::size_t entry_scope = next_scope_++;
        path_.ids.back() = entry_scope;
        std::size_t after_labels = 0;
        for (std::size_t i = 0; i < body.statements.size(); ++i) {
            const Stmt& stmt = *body.statements[i];
            switch (stmt.kind()) {
            case StmtKind::label: {
                const auto& node = *stmt.get<LabelStmt>();
                LabelRecord record;
                record.name = node.name;
                record.span = stmt.span;
                record.line = line_of(stmt.span);
                record.path = path_;
                after_labels = std::max(after_labels, i + 1);
                while (after_labels < body.statements.size() &&
                       is_noop_statement(*body.statements[after_labels]))
                    ++after_labels;
                const bool trailing = after_labels == body.statements.size();
                record.active_locals = !has_trailing_condition && trailing ? entry_locals : active_;
                record.reported_line = trailing ? body.closing_line
                                                : body.statements[after_labels]->span.begin.line;
                for (const auto& existing : scopes_->labels) {
                    if (existing.name == record.name && existing.path.is_prefix_of(record.path)) {
                        add(stmt.span, node.name,
                            "label '" + node.name + "' already defined on line " +
                                std::to_string(existing.line), record.reported_line);
                        break;
                    }
                }
                scopes_->labels.push_back(std::move(record));
                break;
            }
            case StmtKind::goto_: {
                const auto& node = *stmt.get<GotoStmt>();
                GotoRecord record;
                record.name = node.label;
                record.span = node.label_span;
                record.line = line_of(stmt.span);
                record.path = path_;
                record.active_locals = active_;
                scopes_->gotos.push_back(std::move(record));
                break;
            }
            case StmtKind::break_:
                if (loops_ == 0)
                    add(stmt.span, "break", "break outside loop at line " +
                        std::to_string(line_of(stmt.span)), function_closing_line_);
                break;
            case StmtKind::local: {
                const auto& node = *stmt.get<LocalStmt>();
                for (const auto& decl : node.names) declare_local(decl.name);
                break;
            }
            case StmtKind::do_: nested(stmt.get<DoStmt>()->body); break;
            case StmtKind::while_: {
                ++loops_;
                nested(stmt.get<WhileStmt>()->body);
                --loops_;
                break;
            }
            case StmtKind::repeat: {
                ++loops_;
                nested(stmt.get<RepeatStmt>()->body, true);
                --loops_;
                break;
            }
            case StmtKind::if_: {
                const auto& node = *stmt.get<IfStmt>();
                for (const auto& clause : node.clauses) nested(clause.body);
                if (node.else_body) nested(*node.else_body);
                break;
            }
            case StmtKind::numeric_for: {
                const auto& node = *stmt.get<NumericForStmt>();
                const std::size_t before = active_;
                declare_local(node.var);
                ++loops_;
                nested(node.body);
                --loops_;
                active_ = before;
                break;
            }
            case StmtKind::generic_for: {
                const auto& node = *stmt.get<GenericForStmt>();
                const std::size_t before = active_;
                for (const auto& decl : node.names) declare_local(decl.name);
                ++loops_;
                nested(node.body);
                --loops_;
                active_ = before;
                break;
            }
            // Nested functions are separate label scopes; `validate_labels`
            // checks each one independently through `walk_functions`.
            case StmtKind::local_function:
                declare_local(stmt.get<LocalFunctionStmt>()->name);
                break;
            case StmtKind::function_decl: break;
            default: break;
            }
        }
        active_ = entry_locals;
    }

    /// Validate a nested block in a fresh scope derived from the current one.
    void nested(const Block& body, bool has_trailing_condition = false) {
        path_.ids.push_back(0);
        block(body, has_trailing_condition);
        path_.ids.pop_back();
    }

    LabelCheck& out_;
    FunctionScopes* scopes_ = nullptr;
    ScopePath path_;
    std::size_t active_ = 0;
    std::size_t function_closing_line_ = 0;
    std::size_t loops_ = 0;
    std::size_t next_scope_ = 1;
};

/// Collect the body of every function (named, local and anonymous) that occurs
/// in a statement list, including functions nested inside expressions such as
/// table constructors and call arguments. Plain nested blocks are traversed but
/// never collected: they share the enclosing function's label scope.
inline void walk_functions(const Block& body, std::vector<const Block*>& out);
inline void walk_expression(const Expr& expr, std::vector<const Block*>& out);

inline void walk_expressions(const std::vector<ExprPtr>& list, std::vector<const Block*>& out) {
    for (const auto& expr : list) walk_expression(*expr, out);
}

inline void walk_expression(const Expr& expr, std::vector<const Block*>& out) {
    switch (expr.kind()) {
    case ExprKind::unary: walk_expression(*expr.get<UnaryExpr>()->operand, out); break;
    case ExprKind::binary:
        walk_expression(*expr.get<BinaryExpr>()->lhs, out);
        walk_expression(*expr.get<BinaryExpr>()->rhs, out);
        break;
    case ExprKind::index:
        walk_expression(*expr.get<IndexExpr>()->object, out);
        walk_expression(*expr.get<IndexExpr>()->key, out);
        break;
    case ExprKind::call:
        walk_expression(*expr.get<CallExpr>()->callee, out);
        walk_expressions(expr.get<CallExpr>()->args, out);
        break;
    case ExprKind::method_call:
        walk_expression(*expr.get<MethodCallExpr>()->object, out);
        walk_expressions(expr.get<MethodCallExpr>()->args, out);
        break;
    case ExprKind::function: walk_functions(expr.get<FunctionExpr>()->function->body, out); break;
    case ExprKind::table:
        for (const auto& field : expr.get<TableExpr>()->fields) {
            if (field.key) walk_expression(*field.key, out);
            walk_expression(*field.value, out);
        }
        break;
    case ExprKind::paren: walk_expression(*expr.get<ParenExpr>()->inner, out); break;
    default: break;
    }
}

inline void walk_block_functions(const Block& body, std::vector<const Block*>& out);

inline void walk_functions(const Block& body, std::vector<const Block*>& out) {
    out.push_back(&body);
    walk_block_functions(body, out);
}

inline void walk_block_functions(const Block& body, std::vector<const Block*>& out) {
    for (const auto& stmt : body.statements) {
        switch (stmt->kind()) {
        case StmtKind::local:
            walk_expressions(stmt->get<LocalStmt>()->values, out);
            break;
        case StmtKind::assign:
            walk_expressions(stmt->get<AssignStmt>()->targets, out);
            walk_expressions(stmt->get<AssignStmt>()->values, out);
            break;
        case StmtKind::call: walk_expression(*stmt->get<CallStmt>()->call, out); break;
        case StmtKind::do_: walk_block_functions(stmt->get<DoStmt>()->body, out); break;
        case StmtKind::while_:
            walk_expression(*stmt->get<WhileStmt>()->cond, out);
            walk_block_functions(stmt->get<WhileStmt>()->body, out);
            break;
        case StmtKind::repeat:
            walk_block_functions(stmt->get<RepeatStmt>()->body, out);
            walk_expression(*stmt->get<RepeatStmt>()->cond, out);
            break;
        case StmtKind::if_: {
            const auto& node = *stmt->get<IfStmt>();
            for (const auto& clause : node.clauses) {
                walk_expression(*clause.cond, out);
                walk_block_functions(clause.body, out);
            }
            if (node.else_body) walk_block_functions(*node.else_body, out);
            break;
        }
        case StmtKind::numeric_for: {
            const auto& node = *stmt->get<NumericForStmt>();
            walk_expression(*node.init, out);
            walk_expression(*node.limit, out);
            if (node.step) walk_expression(*node.step, out);
            walk_block_functions(node.body, out);
            break;
        }
        case StmtKind::generic_for:
            walk_expressions(stmt->get<GenericForStmt>()->values, out);
            walk_block_functions(stmt->get<GenericForStmt>()->body, out);
            break;
        case StmtKind::function_decl:
            walk_functions(stmt->get<FunctionDeclStmt>()->function->body, out);
            break;
        case StmtKind::local_function:
            walk_functions(stmt->get<LocalFunctionStmt>()->function->body, out);
            break;
        case StmtKind::return_: walk_expressions(stmt->get<ReturnStmt>()->values, out); break;
        default: break;
        }
    }
}

}  // namespace parser_detail

inline LabelCheck validate_labels(const Chunk& chunk) {
    LabelCheck result;
    std::vector<const Block*> functions;
    parser_detail::walk_functions(chunk.body, functions);
    parser_detail::LabelChecker checker(result);
    for (const Block* body : functions) checker.function(*body);
    return result;
}

}  // namespace ccamr
