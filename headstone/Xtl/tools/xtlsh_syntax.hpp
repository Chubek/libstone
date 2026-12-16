#pragma once

#include <algorithm>
#include <cstddef>
#include <string_view>
#include <vector>

namespace xtlsh {

enum class Token { text, command, comment, string, variable, number, bracket, escape, count };

constexpr bool horizontal_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\v' || c == '\f';
}

constexpr bool name_byte(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z') || c == '_' || c == ':';
}

constexpr bool numeric_word(std::string_view word) {
    if (word.starts_with('-') || word.starts_with('+')) word.remove_prefix(1);
    if (word.starts_with('.')) word.remove_prefix(1);
    if (word.empty() || word.front() < '0' || word.front() > '9') return false;
    return word.find_first_not_of("0123456789abcdefABCDEFxXoObB.eE+-") == word.npos;
}

// An editor lexer tolerates unfinished tokens. Tcl_CommandComplete is still
// the authority on whether Enter should submit the buffer to the runtime.
class Syntax {
public:
    static constexpr auto none = std::string_view::npos;

    explicit Syntax(std::string_view text, unsigned level = 0)
        : roles(text.size(), Token::text), pairs(text.size(), none) {
        std::vector<Frame> stack{{Mode::script}};
        std::vector<std::size_t> bodies;
        for (std::size_t i = 0; i < text.size(); ++i) {
            auto& current = stack.back();
            const char ch = text[i];
            const auto body = current.mode;
            if (body == Mode::comment && ch == '\n') {
                stack.pop_back();
                next_command(stack.back());
                continue;
            }
            if (ch == '\\') {
                roles[i] = body == Mode::comment ? Token::comment : Token::escape;
                if (i + 1 == text.size()) {
                    if (body != Mode::comment) continued = true;
                } else {
                    const bool newline = text[i + 1] == '\n';
                    roles[i + 1] = roles[i];
                    ++i;
                    if (body == Mode::script) {
                        if (newline) current.in_word = false;
                        else start_word(current);
                    }
                }
                continue;
            }
            if (body == Mode::comment) {
                roles[i] = Token::comment;
                continue;
            }
            if (current.close && ch == current.close) {
                pairs[i] = current.open;
                pairs[current.open] = i;
                roles[i] = ch == '"' ? Token::string : Token::bracket;
                stack.pop_back();
                continue;
            }
            if (body == Mode::literal || body == Mode::varname) {
                if (ch == '{') open(stack, body, i, '}');
                else roles[i] = body == Mode::literal ? Token::string : Token::variable;
                continue;
            }
            if (body == Mode::script) {
                if (ch == '\n' || ch == ';') {
                    next_command(current);
                    continue;
                }
                if (horizontal_space(ch)) {
                    current.in_word = false;
                    continue;
                }
                if (ch == '#' && current.word == 0) {
                    roles[i] = Token::comment;
                    stack.push_back({Mode::comment});
                    continue;
                }
                if (!current.in_word) {
                    start_word(current);
                    if (ch == '{' || ch == '"') {
                        if (ch == '{' && level < 12 && script_body(current)) bodies.push_back(i);
                        open(stack, ch == '{' ? Mode::literal : Mode::quote, i, ch == '{' ? '}' : '"');
                        continue;
                    }
                }
            }
            if (ch == '[') {
                open(stack, Mode::script, i, ']');
            } else if (ch == '$') {
                roles[i] = Token::variable;
                if (i + 1 < text.size() && text[i + 1] == '{') {
                    open(stack, Mode::varname, ++i, '}');
                } else {
                    while (i + 1 < text.size() && name_byte(text[i + 1])) roles[++i] = Token::variable;
                    if (i + 1 < text.size() && text[i + 1] == '(') open(stack, Mode::index, ++i, ')');
                }
            } else if (body == Mode::quote) {
                roles[i] = Token::string;
            } else if (body == Mode::index) {
                roles[i] = Token::variable;
            } else {
                auto end = i + 1;
                while (end < text.size() && !horizontal_space(text[end]) &&
                       std::string_view{"\n;\\[$"}.find(text[end]) == none &&
                       text[end] != current.close) ++end;
                const auto role = current.word == 1 ? Token::command :
                                  numeric_word(text.substr(i, end - i)) ? Token::number : Token::text;
                std::fill(roles.begin() + i, roles.begin() + end, role);
                const bool starts_word = i == 0 || horizontal_space(text[i - 1]) ||
                    std::string_view{";\n["}.find(text[i - 1]) != none;
                const bool ends_word = end == text.size() || horizontal_space(text[end]) ||
                    text[end] == ';' || text[end] == '\n' || text[end] == current.close;
                if (starts_word && ends_word) {
                    const auto word = text.substr(i, end - i);
                    if (current.word == 1) current.command = word;
                    else if (current.word == 2) current.subcommand = word;
                    if (word == "then" || word == "else") current.if_body = current.word + 1;
                    else if (word == "elseif") current.if_body = current.word + 2;
                }
                i = end - 1;
            }
        }
        for (const auto& frame : stack) {
            if (frame.close == '}' || frame.close == ']' || frame.close == ')') ++depth;
            if (frame.close) innermost = frame.close;
        }
        for (const auto start : bodies) {
            const auto stop = pairs[start];
            const auto length = (stop == none ? text.size() : stop) - start - 1;
            const Syntax body(text.substr(start + 1, length), level + 1);
            for (std::size_t i = 0; i < length; ++i) {
                roles[start + 1 + i] = body.roles[i];
                pairs[start + 1 + i] = body.pairs[i] == none ? none : start + 1 + body.pairs[i];
            }
            if (stop != none) continue;
            depth = 0;
            for (const auto& frame : stack) {
                if (frame.close == '}' || frame.close == ']' || frame.close == ')') ++depth;
                if (frame.open == start && frame.close == '}') break;
            }
            depth += body.depth;
            innermost = body.innermost ? body.innermost : '}';
            continued = body.continued;
        }
    }

    std::vector<Token> roles;
    std::vector<std::size_t> pairs;
    unsigned depth{};
    char innermost{};
    bool continued{};

private:
    enum class Mode { script, literal, quote, index, varname, comment };

    struct Frame {
        Mode mode;
        std::size_t open{};
        char close{};
        unsigned word{};
        bool in_word{};
        std::string_view command{};
        std::string_view subcommand{};
        unsigned if_body{3};
    };

    static void start_word(Frame& frame) {
        if (!frame.in_word) ++frame.word;
        frame.in_word = true;
    }

    static void next_command(Frame& frame) {
        frame.word = 0;
        frame.in_word = false;
        frame.command = {};
        frame.subcommand = {};
        frame.if_body = 3;
    }

    static bool script_body(const Frame& frame) {
        auto command = frame.command;
        if (command.starts_with("::")) command.remove_prefix(2);
        const auto word = frame.word;
        if (command == "proc") return word == 4;
        if (command == "while") return word == 3;
        if (command == "for") return word == 2 || word == 4 || word == 5;
        if (command == "catch") return word == 2;
        if (command == "namespace") return word == 4 && frame.subcommand == "eval";
        if (command == "if") return word == frame.if_body;
        return false;
    }

    void open(std::vector<Frame>& stack, Mode mode, std::size_t at, char close) {
        roles[at] = mode == Mode::quote ? Token::string : Token::bracket;
        stack.push_back({mode, at, close});
    }
};

} // namespace xtlsh
