#pragma once
/// @file parser.hpp
/// @implstring Recursive-descent parser for the Lua 5.4 grammar, with Lua's own
/// precedence/associativity table (including right-associative `^` and `..`),
/// precise `unexpected symbol near 'X'` / `'<token>' expected near 'Y'`
/// diagnostics carrying spans, and `Limits`-bounded recursion and node counts.
/// Parsing is purely syntactic: no name resolution, no builtin knowledge, no
/// `_ENV` handling and no multi-return adjustment (the tree records where
/// adjustment applies). `validate_labels`/`check_labels` implement Lua's label
/// visibility, duplicate-label, jump-into-local-scope and break-outside-loop
/// rules as a separate structured pass; `parse` runs it and throws the first
/// violation as an `ErrorCategory::syntax` error, like upstream's parser.
#include "ast.hpp"
#include "diagnostic.hpp"
#include "lexer.hpp"
#include "number.hpp"
#include "source.hpp"
#include <cstddef>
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
};

struct GotoRecord {
    std::string name;
    Span span;
    ScopePath path;
    std::size_t active_locals = 0;
    std::size_t line = 0;
};

/// Labels and gotos of one function body, plus the local names declared in it.
struct FunctionScopes {
    std::vector<LabelRecord> labels;
    std::vector<GotoRecord> gotos;
    std::vector<std::string> locals;  // declaration order, for error messages
};

}  // namespace parser_detail

/// Structured check of every function body in a chunk. Issues are produced in a
/// deterministic traversal order: label/break issues in source order, then
/// unresolved-goto issues for each function.
LabelCheck validate_labels(const Chunk& chunk);

/// Throwing form: raises the first issue as `ErrorCategory::syntax`.
inline void check_labels(const Chunk& chunk) {
    const LabelCheck result = validate_labels(chunk);
    if (!result.ok()) throw Error(result.issues.front().span, result.issues.front().message,
                                  ErrorCategory::syntax);
}

// ---------------------------------------------------------------------------
// Parser
// ---------------------------------------------------------------------------

/// Bounded recursive-descent parser. One instance parses one chunk; it keeps the
/// token vector alive while building the tree but stores nothing that points
/// back into the source or the tokens.
class Parser {
public:
    Parser(std::string_view source, Limits limits = {})
        : limits_(limits), tokens_(lex(source, limits)) {
        if (tokens_.empty() || tokens_.back().kind != TokenKind::end)
            throw Error(Span{}, "lexer did not terminate the token stream with 'end'",
                        ErrorCategory::internal);
        vararg_.push_back(true);  // the main chunk is variadic
    }

    Chunk parse() {
        Chunk chunk;
        chunk.body = block();
        // Lua's mainfunc ends with `checknext(ls, TK_EOS)`: a statement after a
        // top-level `return` is reported as `'<eof>' expected near 'X'`.
        if (!check(TokenKind::end)) expected(TokenKind::end, peek());
        chunk.span = chunk.body.span;
        check_labels(chunk);
        return chunk;
    }

private:
    // -- token helpers ------------------------------------------------------

    const Token& peek() const noexcept { return tokens_[pos_]; }
    const Token& peek(std::size_t ahead) const noexcept {
        const std::size_t at = pos_ + ahead;
        return tokens_[at < tokens_.size() ? at : tokens_.size() - 1];
    }
    const Token& advance() noexcept {
        const Token& token = tokens_[pos_];
        if (pos_ + 1 < tokens_.size()) ++pos_;
        return token;
    }
    bool check(TokenKind kind) const noexcept { return peek().kind == kind; }
    bool take(TokenKind kind) noexcept {
        if (!check(kind)) return false;
        advance();
        return true;
    }
    Position previous_end() const noexcept {
        return pos_ == 0 ? peek().span.begin : tokens_[pos_ - 1].span.end;
    }

    /// Lua's `txtToken`: the spelling used after `near`. Symbols, keywords, names
    /// and numerals are quoted; `<eof>` is bare, exactly as upstream prints it.
    /// String tokens show their decoded bytes in inner double quotes because the
    /// lexer does not retain the raw spelling (the one documented wording gap).
    static std::string near_text(const Token& token) {
        switch (token.kind) {
        case TokenKind::end: return "<eof>";
        case TokenKind::name:
        case TokenKind::number: return "'" + token.text + "'";
        case TokenKind::string: return "'\"" + token.text + "\"'";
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
        throw Error(found.span, token_spelling(wanted) + " expected near " + near_text(found),
                    ErrorCategory::syntax);
    }

    const Token& expect(TokenKind wanted) {
        if (!check(wanted)) expected(wanted, peek());
        return advance();
    }

    /// `unexpected symbol near X`
    [[noreturn]] void unexpected(const Token& token) const {
        throw Error(token.span, "unexpected symbol near " + near_text(token), ErrorCategory::syntax);
    }

    [[noreturn]] void syntax_error(const Token& token, const std::string& message) const {
        throw Error(token.span, message + " near " + near_text(token), ErrorCategory::syntax);
    }

    [[noreturn]] void limit_error(const Token& token, const std::string& message) const {
        throw Error(token.span, message, ErrorCategory::limit);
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

    // -- grammar: statements ------------------------------------------------

    Span span_from(Position begin) const noexcept { return Span{begin, previous_end()}; }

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
        expect(TokenKind::kw_end);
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
        expect(TokenKind::kw_end);
        return make_statement(span_from(begin), std::move(node));
    }

    StmtPtr repeat_statement() {
        const Position begin = peek().span.begin;
        advance();  // 'repeat'
        enter(peek());
        RepeatStmt node;
        node.body = block();
        expect(TokenKind::kw_until);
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
            expect(TokenKind::kw_then);
            clause.body = block();
            leave();
            clause.span = span_from(clause_begin);
            node.clauses.push_back(std::move(clause));
            if (!take(TokenKind::kw_elseif)) break;
        }
        if (take(TokenKind::kw_else)) {
            node.else_body = std::make_unique<Block>(block());
        }
        expect(TokenKind::kw_end);
        return make_statement(span_from(begin), std::move(node));
    }

    StmtPtr for_statement() {
        const Position begin = peek().span.begin;
        advance();  // 'for'
        enter(peek());
        const Token first = expect(TokenKind::name);
        StmtPtr result;
        if (take(TokenKind::assign)) {
            NumericForStmt node;
            node.var = first.text;
            node.var_span = first.span;
            count_local(first);
            node.init = expression();
            expect(TokenKind::comma);
            node.limit = expression();
            if (take(TokenKind::comma)) node.step = expression();
            expect(TokenKind::kw_do);
            node.body = block();
            expect(TokenKind::kw_end);
            result = make_statement(span_from(begin), std::move(node));
        } else {
            GenericForStmt node;
            LocalDecl name;
            name.name = first.text;
            name.span = first.span;
            node.names.push_back(std::move(name));
            while (take(TokenKind::comma)) {
                const Token extra = expect(TokenKind::name);
                LocalDecl more;
                more.name = extra.text;
                more.span = extra.span;
                node.names.push_back(std::move(more));
            }
            count_local(first, node.names.size());
            if (!take(TokenKind::kw_in)) {
                // Lua: "'=' or 'in' expected near '<'".
                throw Error(peek().span, "'=' or 'in' expected near " + near_text(peek()),
                            ErrorCategory::syntax);
            }
            node.values = expression_list();
            expect(TokenKind::kw_do);
            node.body = block();
            expect(TokenKind::kw_end);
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
            node.function = function_body(false);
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
                    if (saw_close)
                        throw Error(decl.span, "multiple to-be-closed variables in local list",
                                    ErrorCategory::syntax);
                    saw_close = true;
                } else {
                    throw Error(attr.span, "unknown attribute '" + attr.text + "'",
                                ErrorCategory::syntax);
                }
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
        node.function = function_body(method);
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
            while (take(TokenKind::comma)) node.targets.push_back(suffixed_expression());
            for (const auto& target : node.targets) {
                if (target->kind() != ExprKind::name && target->kind() != ExprKind::index)
                    syntax_error(peek(), "syntax error");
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

    /// Binary operator priorities, copied from Lua 5.4's `priority` table:
    /// `left` gates continuation, `right` bounds the right operand (so a
    /// right-associative operator has right < left). 0 means "not an operator".
    static int left_priority(TokenKind kind) noexcept {
        switch (kind) {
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
        default: return 0;
        }
    }

    static int right_priority(TokenKind kind) noexcept {
        return kind == TokenKind::concat ? 8 : kind == TokenKind::caret ? 13 : left_priority(kind);
    }

    /// Lua's `UNARY_PRIORITY`, below `^` (14) and above `*` (11).
    static constexpr int unary_priority = 12;

    static bool is_unary(TokenKind kind) noexcept {
        return kind == TokenKind::kw_not || kind == TokenKind::hash || kind == TokenKind::minus ||
               kind == TokenKind::tilde;
    }

    ExprPtr expression() { return sub_expression(0); }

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
            node.operand = sub_expression(unary_priority);
            auto expr = std::make_unique<Expr>();
            expr->span = Span{op.span.begin, node.operand->span.end};
            expr->node = std::move(node);
            left = std::move(expr);
            count_node(op);
        } else {
            left = simple_expression();
        }
        while (left_priority(peek().kind) > limit) {
            const Token op = advance();
            count_node(op);
            BinaryExpr node;
            node.op = op.kind;
            node.lhs = std::move(left);
            node.rhs = sub_expression(right_priority(op.kind));
            auto expr = std::make_unique<Expr>();
            expr->span = Span{node.lhs->span.begin, node.rhs->span.end};
            expr->node = std::move(node);
            left = std::move(expr);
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
            advance();
            if (!vararg_.back())
                throw Error(token.span, "cannot use '...' outside a vararg function",
                            ErrorCategory::syntax);
            return make_expression(token.span, VarargExpr{});
        }
        case TokenKind::kw_function: {
            advance();
            FunctionExpr node;
            node.function = function_body(false);
            auto expr = std::make_unique<Expr>();
            expr->span = Span{token.span.begin, previous_end()};
            expr->node = std::move(node);
            return expr;
        }
        case TokenKind::lbrace: return table_constructor();
        default: return suffixed_expression();
        }
    }

    template <class Payload>
    static ExprPtr make_expression(Span span, Payload payload) {
        auto expr = std::make_unique<Expr>();
        expr->span = span;
        expr->node = std::move(payload);
        return expr;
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
                auto result = std::make_unique<Expr>();
                result->span = Span{node.object->span.begin, field.span.end};
                result->node = std::move(node);
                expr = std::move(result);
                count_node(token);
                break;
            }
            case TokenKind::lbracket: {
                advance();
                IndexExpr node;
                node.object = std::move(expr);
                node.key = expression();
                const Token close = expect(TokenKind::rbracket);
                auto result = std::make_unique<Expr>();
                result->span = Span{node.object->span.begin, close.span.end};
                result->node = std::move(node);
                expr = std::move(result);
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
                node.args = call_arguments();
                auto result = std::make_unique<Expr>();
                result->span = Span{node.object->span.begin, previous_end()};
                result->node = std::move(node);
                expr = std::move(result);
                count_node(token);
                break;
            }
            default:
                if (!starts_arguments(token.kind)) return expr;
                {
                    CallExpr node;
                    node.callee = std::move(expr);
                    node.args = call_arguments();
                    auto result = std::make_unique<Expr>();
                    result->span = Span{node.callee->span.begin, previous_end()};
                    result->node = std::move(node);
                    expr = std::move(result);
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
            const Token close = expect(TokenKind::rparen);
            auto expr = std::make_unique<Expr>();
            expr->span = Span{token.span.begin, close.span.end};
            expr->node = std::move(node);
            return expr;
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
            expect(TokenKind::rparen);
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
        unexpected(token);
    }

    /// `'{' [field {fieldsep field} [fieldsep]] '}'`
    ExprPtr table_constructor() {
        const Token open = expect(TokenKind::lbrace);
        auto expr = std::make_unique<Expr>();
        TableExpr node;
        while (!check(TokenKind::rbrace)) {
            if (check(TokenKind::end)) expected(TokenKind::rbrace, peek());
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
            node.fields.push_back(std::move(field));
            if (!take(TokenKind::comma) && !take(TokenKind::semicolon)) break;
        }
        expect(TokenKind::rbrace);
        expr->span = Span{open.span.begin, previous_end()};
        expr->node = std::move(node);
        return expr;
    }

    /// `'(' [parlist] ')' block 'end'`
    std::unique_ptr<Function> function_body(bool method) {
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
                        throw Error(peek().span,
                                    "<name> or '...' expected near " + near_text(peek()),
                                    ErrorCategory::syntax);
                    const Token name = advance();
                    count_local(name);
                    Param param;
                    param.name = name.text;
                    param.span = name.span;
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
        vararg_.push_back(function->vararg);
        function->body = block();
        vararg_.pop_back();
        expect(TokenKind::kw_end);
        leave();
        function->span = Span{open.span.begin, previous_end()};
        return function;
    }

    // -- state --------------------------------------------------------------

    Limits limits_;
    std::vector<Token> tokens_;
    std::size_t pos_ = 0;
    std::size_t depth_ = 0;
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
                        std::to_string(jump.line));
                continue;
            }
            if (jump.active_locals < target->active_locals) {
                // Lua reports the first local whose scope the jump would enter.
                const std::string local = jump.active_locals < scopes.locals.size()
                                              ? scopes.locals[jump.active_locals]
                                              : std::string("?");
                add(jump.span, jump.name,
                    "<goto " + jump.name + "> at line " + std::to_string(jump.line) +
                        " jumps into the scope of '" + local + "'");
            }
        }
        scopes_ = nullptr;
    }

private:
    void add(Span span, std::string label, std::string message) {
        out_.issues.push_back(LabelIssue{span, std::move(message), std::move(label)});
    }

    static std::size_t line_of(Span span) noexcept { return span.begin.line; }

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

    void block(const Block& body) {
        const std::size_t entry_locals = active_;
        const std::size_t entry_scope = next_scope_++;
        path_.ids.back() = entry_scope;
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
                record.active_locals = trailing_noops(body, i) ? entry_locals : active_;
                for (const auto& existing : scopes_->labels) {
                    if (existing.name == record.name && existing.path.ids == record.path.ids) {
                        add(stmt.span, node.name,
                            "label '" + node.name + "' already defined on line " +
                                std::to_string(existing.line));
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
                if (loops_ == 0) add(stmt.span, "break", "break outside loop near 'break'");
                break;
            case StmtKind::local: {
                const auto& node = *stmt.get<LocalStmt>();
                for (const auto& decl : node.names) scopes_->locals.push_back(decl.name);
                active_ += node.names.size();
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
                nested(stmt.get<RepeatStmt>()->body);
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
                scopes_->locals.push_back(node.var);
                ++active_;
                ++loops_;
                nested(node.body);
                --loops_;
                --active_;
                break;
            }
            case StmtKind::generic_for: {
                const auto& node = *stmt.get<GenericForStmt>();
                for (const auto& decl : node.names) scopes_->locals.push_back(decl.name);
                active_ += node.names.size();
                ++loops_;
                nested(node.body);
                --loops_;
                active_ -= node.names.size();
                break;
            }
            // Nested functions are separate label scopes; `validate_labels`
            // checks each one independently through `walk_functions`.
            case StmtKind::function_decl:
            case StmtKind::local_function: break;
            default: break;
            }
        }
        active_ = entry_locals;
    }

    /// Lua's `createlabel(last)`: a label followed only by no-op statements is
    /// treated as already outside the scope of the block's locals.
    static bool trailing_noops(const Block& body, std::size_t index) {
        for (std::size_t i = index + 1; i < body.statements.size(); ++i)
            if (!is_noop_statement(*body.statements[i])) return false;
        return true;
    }

    /// Validate a nested block in a fresh scope derived from the current one.
    void nested(const Block& body) {
        path_.ids.push_back(0);
        block(body);
        path_.ids.pop_back();
    }

    LabelCheck& out_;
    FunctionScopes* scopes_ = nullptr;
    ScopePath path_;
    std::size_t active_ = 0;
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
