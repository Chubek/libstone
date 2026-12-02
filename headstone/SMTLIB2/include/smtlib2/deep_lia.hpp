#pragma once
#include "ints.hpp"

namespace smtlib2::detail {
// Sort-check a deep spine of simultaneous lets without constructing a recursive
// SExpr, expanding substitutions, or claiming the bounded solver can decide it.
// This path accepts only the linear/Core fragment below. Unsupported term forms
// are refused before the assertion enters the context.
class DeepLiaReader {
    enum class Sort { boolean, integer, free_constant, coefficient, numeral };
    struct Application {
        std::string op;
        Span span;
        std::vector<Sort> args;
    };
    const std::vector<Token>& tokens_;
    std::size_t next_, end_;
    std::map<std::string, Sort> symbols_;
    const Token& peek() const {
        if (next_ == end_) throw Error(tokens_[end_ - 1].span, "incomplete deep assertion", ErrorCategory::syntax);
        return tokens_[next_];
    }
    void take(TokenKind kind) {
        if (peek().kind != kind) throw Error(peek().span, "malformed deep assertion", ErrorCategory::syntax);
        ++next_;
    }
    static std::string symbol(const Token& token) {
        if (token.kind == TokenKind::quoted_symbol) return token.text.substr(1, token.text.size() - 2);
        if (token.kind == TokenKind::atom) return token.text;
        throw Error(token.span, "expected symbol in deep assertion", ErrorCategory::syntax);
    }
    static Sort result(const Application& app) {
        const auto& a = app.args;
        const auto& op = app.op;
        auto require = [&](bool ok) {
            if (!ok) throw Error(app.span, "wrong rank for " + op, ErrorCategory::semantic);
        };
        require(!a.empty());
        const bool boolean = a[0] == Sort::boolean;
        const bool same = std::all_of(a.begin(), a.end(), [&](Sort s) { return (s == Sort::boolean) == boolean; });
        if (op == "ite") {
            require(a.size() == 3 && boolean && (a[1] == Sort::boolean) == (a[2] == Sort::boolean));
            return a[1] == Sort::boolean ? Sort::boolean : Sort::integer;
        }
        if (op == "=" || op == "distinct") { require(a.size() >= 2 && same); return Sort::boolean; }
        if (op == "not" || op == "and" || op == "or" || op == "xor" || op == "=>") {
            require(boolean && same && (op == "not" ? a.size() == 1 : a.size() >= 2));
            return Sort::boolean;
        }
        require(!boolean && same);
        if (op == "<" || op == "<=" || op == ">" || op == ">=") { require(a.size() >= 2); return Sort::boolean; }
        if (op == "-" && a.size() == 1) return a.front() == Sort::numeral ? Sort::coefficient : Sort::integer;
        require(a.size() >= 2);
        if (op == "*") {
            auto operand = [](Sort sort) {
                if (sort == Sort::free_constant) return ints::ProductOperand::free_constant;
                if (sort == Sort::numeral || sort == Sort::coefficient) return ints::ProductOperand::coefficient;
                return ints::ProductOperand::other;
            };
            require(a.size() == 2 && ints::coefficient_product(operand(a[0]), operand(a[1])));
        } else require(op == "+" || op == "-");
        return Sort::integer;
    }
    Sort term() {
        std::vector<Application> stack;
        for (;;) {
            const auto& token = peek();
            if (token.kind == TokenKind::lparen) {
                ++next_;
                const auto& head = peek();
                if (head.kind == TokenKind::reserved && (head.text == "forall" || head.text == "exists"))
                    throw Error(head.span, "quantifier in QF_LIA", ErrorCategory::semantic);
                if (head.kind == TokenKind::reserved || head.kind == TokenKind::lparen)
                    throw Error(head.span, "term form outside deep LIA fragment", ErrorCategory::unsupported);
                auto op = symbol(head);
                if (!ints::builtin(op)) {
                    if (symbols_.count(op)) throw Error(head.span, "constant applied as function", ErrorCategory::semantic);
                    throw Error(head.span, "undeclared operator: " + op, ErrorCategory::semantic);
                }
                stack.push_back({std::move(op), head.span, {}});
                ++next_;
                continue;
            }
            Sort sort;
            if (token.kind == TokenKind::rparen) {
                if (stack.empty()) throw Error(token.span, "expected term", ErrorCategory::syntax);
                sort = result(stack.back());
                stack.pop_back();
            } else if (token.kind == TokenKind::numeral) sort = Sort::numeral;
            else {
                auto key = symbol(token);
                if (key == "true" || key == "false") sort = Sort::boolean;
                else {
                    auto i = symbols_.find(key);
                    if (i == symbols_.end()) throw Error(token.span, "undeclared constant: " + key, ErrorCategory::semantic);
                    sort = i->second;
                }
            }
            ++next_;
            if (stack.empty()) return sort;
            stack.back().args.push_back(sort);
        }
    }
public:
    DeepLiaReader(const std::vector<Token>& tokens, std::size_t begin, std::size_t end,
                  const std::map<std::string, int>& declarations)
        : tokens_(tokens), next_(begin), end_(end) {
        for (const auto& entry : declarations)
            symbols_.emplace(entry.first, entry.second == 0 ? Sort::boolean : Sort::free_constant);
    }
    void validate() {
        take(TokenKind::lparen);
        if (peek().text != "assert") throw Error(peek().span, "nesting limit exceeded", ErrorCategory::resource_limit);
        ++next_;
        std::size_t lets = 0;
        while (peek().kind == TokenKind::lparen && next_ + 1 < end_ && tokens_[next_ + 1].text == "let") {
            next_ += 2;
            take(TokenKind::lparen);
            std::map<std::string, Sort> bindings;
            do {
                take(TokenKind::lparen);
                const auto& token = peek();
                auto name = symbol(token);
                if (ints::builtin(name) || ((!name.empty() && (name.front() == '.' || name.front() == '@')) &&
                    std::all_of(name.begin(), name.end(), lex_symbol_char)))
                    throw Error(token.span, "reserved let binding", ErrorCategory::semantic);
                ++next_;
                const auto rhs = term();
                if (!bindings.emplace(name, rhs == Sort::boolean ? Sort::boolean : Sort::integer).second)
                    throw Error(token.span, "duplicate let binding", ErrorCategory::semantic);
                take(TokenKind::rparen);
            } while (peek().kind != TokenKind::rparen);
            ++next_;
            for (const auto& entry : bindings) symbols_.insert_or_assign(entry.first, entry.second);
            ++lets;
        }
        if (term() != Sort::boolean) throw Error(tokens_[next_ - 1].span, "assert requires Bool", ErrorCategory::semantic);
        while (lets > 0) { take(TokenKind::rparen); --lets; }
        take(TokenKind::rparen);
        if (next_ != end_) throw Error(peek().span, "unexpected assertion argument", ErrorCategory::syntax);
    }
};
}
