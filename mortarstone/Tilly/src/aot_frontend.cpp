#include "aot.hpp"

#include <algorithm>
#include <charconv>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace tilly_aot {
namespace {

std::string_view view(tilly_string_t text) {
    return text.size ? std::string_view(text.data, text.size) : std::string_view{};
}

std::string_view head(const tilly_form_t *form) { return view(tilly_form_head(form)); }
std::string_view args(const tilly_form_t *form) { return view(tilly_form_arguments(form)); }
std::string_view payload(const tilly_form_t *form) { return view(tilly_form_payload(form)); }

[[noreturn]] void reject(const tilly_form_t *form, std::string_view message) {
    throw std::runtime_error("byte " + std::to_string(tilly_form_offset(form)) +
                             ": " + std::string(message));
}

void reject_meta(const tilly_form_t *form) {
    if (head(form) == "%meta") reject(form, "meta directives are unsupported in native AOT");
}

constexpr std::string_view whitespace = " \t\r\n\v\f";

std::string_view trim(std::string_view text) {
    const auto first = text.find_first_not_of(whitespace);
    if (first == text.npos) return {};
    return text.substr(first, text.find_last_not_of(whitespace) - first + 1);
}

bool digit(char c) { return c >= '0' && c <= '9'; }
bool name_start(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_'; }
bool name_char(char c) { return name_start(c) || digit(c); }

bool identifier(std::string_view text) {
    return !text.empty() && name_start(text.front()) &&
           std::ranges::all_of(text.substr(1), name_char);
}

using Options = std::unordered_map<std::string_view, std::string_view>;

Options parse_options(const tilly_form_t *form, std::string_view text,
                      std::initializer_list<std::string_view> allowed) {
    Options out;
    if (text.empty()) return out;

    bool quoted = false;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        if (i < text.size()) {
            if (text[i] == '"') quoted = !quoted;
            if (quoted || text[i] != ',') continue;
        }
        const auto part = text.substr(start, i - start);
        const auto colon = part.find(':');
        if (quoted || colon == part.npos) reject(form, "expected a named option");
        const auto key = trim(part.substr(0, colon));
        const auto value = trim(part.substr(colon + 1));
        if (!identifier(key) || value.empty()) reject(form, "invalid named option");
        if (std::ranges::find(allowed, key) == allowed.end())
            reject(form, "unsupported option '" + std::string(key) + "'");
        if (!out.emplace(key, value).second)
            reject(form, "duplicate option '" + std::string(key) + "'");
        start = i + 1;
    }
    return out;
}

struct Prelude {
    bool proc = false;
    bool expr = false;
    bool booleans = false;
    bool strings = false;

    void enable(std::string_view name, const tilly_form_t *form) {
        if (name == "Proc") proc = true;
        else if (name == "Expr") expr = true;
        else if (name == "booleans") booleans = true;
        else if (name == "string") strings = true;
        else if (name != "integer" && name != "Env" && name != "Type" && name != "SExpr")
            reject(form, "unknown Tilly prelude '" + std::string(name) + "'");
    }
};

std::string_view string_option(const tilly_form_t *form, const Options &options,
                               std::string_view name, const Prelude &prelude) {
    const auto it = options.find(name);
    if (it == options.end()) reject(form, "missing option '" + std::string(name) + "'");
    const auto text = it->second;
    if (prelude.strings && text.size() >= 2 && text.front() == '"' && text.back() == '"') {
        const auto contents = text.substr(1, text.size() - 2);
        if (contents.find('"') == contents.npos) return contents;
    }
    if (name_start(text.front()) &&
        std::ranges::all_of(text.substr(1), [](char c) { return name_char(c) || c == '.'; }) &&
        !(prelude.booleans && (text == "true" || text == "false")))
        return text;
    reject(form, "expected a string for option '" + std::string(name) + "'");
}

void require_leaf(const tilly_form_t *form) {
    if (!payload(form).empty() || tilly_form_child_count(form) != 0)
        reject(form, std::string(head(form)) + " takes no body");
}

std::size_t emit(Function &function, Instruction instruction) {
    const auto index = function.instructions.size();
    function.instructions.push_back(instruction);
    return index;
}

class Expression {
public:
    Expression(const tilly_form_t *form, Function &function)
        : form_(form), function_(function) {
        auto text = payload(form);
        while (!(text = trim(text)).empty()) {
            if (tokens_.size() == 512) reject(form_, "expression token limit exceeded");
            const char c = text.front();
            if (digit(c)) {
                std::int64_t value = 0;
                const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
                if (parsed.ec != std::errc{}) reject(form_, "integer literal out of range");
                tokens_.push_back({'n', value});
                text.remove_prefix(static_cast<std::size_t>(parsed.ptr - text.data()));
            } else {
                if (precedence(c) == 0 && c != '(' && c != ')')
                    reject(form_, "Expr:Eval supports only integers and the operators +, -, *");
                tokens_.push_back({c});
                text.remove_prefix(1);
            }
        }
        tokens_.push_back({0});
    }

    std::size_t lower() {
        const auto result = infix(1);
        if (peek() != 0) reject(form_, "trailing expression input");
        return result;
    }

private:
    struct Token {
        char kind;
        std::int64_t value = 0;
    };

    static int precedence(char c) {
        if (c == '*') return 2;
        if (c == '+' || c == '-') return 1;
        return 0;
    }

    char peek() const { return tokens_[next_].kind; }

    std::size_t prefix() {
        const auto token = tokens_[next_++];
        switch (token.kind) {
        case 'n':
            return emit(function_, {Op::literal, token.value});
        case '(': {
            const auto inner = infix(1);
            if (peek() != ')') reject(form_, "expected closing parenthesis");
            ++next_;
            return inner;
        }
        case '+':
            return prefix();
        case '-': {
            const auto operand = prefix();
            const auto zero = emit(function_, {Op::literal, 0});
            return emit(function_, {Op::subtract, 0, zero, operand});
        }
        case 0:
            reject(form_, "incomplete expression");
        default:
            reject(form_, "expected integer, sign, or parenthesis");
        }
    }

    std::size_t infix(int minimum) {
        auto left = prefix();
        while (precedence(peek()) >= minimum) {
            const auto op = tokens_[next_++].kind;
            const auto right = infix(precedence(op) + 1);
            const auto kind = op == '+' ? Op::add : op == '-' ? Op::subtract : Op::multiply;
            left = emit(function_, {kind, 0, left, right});
        }
        return left;
    }

    const tilly_form_t *form_;
    Function &function_;
    std::vector<Token> tokens_;
    std::size_t next_ = 0;
};

std::size_t lower_value(const tilly_form_t *form, const Prelude &prelude, Function &function) {
    reject_meta(form);
    if (head(form) != "Expr:Eval" || tilly_form_child_count(form) != 0)
        reject(form, "expected Expr:Eval with an integer expression");
    if (!prelude.expr) reject(form, "unimported namespace Expr");
    const auto options = parse_options(form, args(form), {"notation"});
    if (options.contains("notation") && string_option(form, options, "notation", prelude) != "infix")
        reject(form, "only infix expression notation is supported");
    return Expression(form, function).lower();
}

Function lower_procedure(const tilly_form_t *definition, const Prelude &prelude) {
    Function function;
    std::unordered_map<std::string_view, std::size_t> bindings;
    bool returns_number = false;
    bool returned = false;

    for (std::size_t i = 0; i < tilly_form_child_count(definition); ++i) {
        const auto *form = tilly_form_child(definition, i);
        reject_meta(form);
        const auto op = head(form);
        if (returned) reject(form, "unreachable form after Proc:Return");

        if (op == "Proc:Param" || op == "Proc:Let") {
            const auto options = op == "Proc:Param" ? parse_options(form, args(form), {"name", "type"})
                                                    : parse_options(form, args(form), {"name"});
            const auto name = string_option(form, options, "name", prelude);
            if (!identifier(name) || name == "__tilly_frames") reject(form, "invalid binding name");
            if (bindings.contains(name)) reject(form, "duplicate binding '" + std::string(name) + "'");
            std::size_t value;
            if (op == "Proc:Param") {
                require_leaf(form);
                if (string_option(form, options, "type", prelude) != "Number")
                    reject(form, "only Number parameters are supported");
                if (function.parameter_count == 6) reject(form, "at most six parameters are supported");
                value = emit(function, {Op::parameter, 0, function.parameter_count++});
            } else {
                if (!payload(form).empty() || tilly_form_child_count(form) != 1)
                    reject(form, "Proc:Let requires exactly one nested Expr:Eval");
                value = lower_value(tilly_form_child(form, 0), prelude, function);
            }
            bindings.emplace(name, value);
        } else if (op == "Proc:Returns") {
            require_leaf(form);
            const auto options = parse_options(form, args(form), {"type"});
            if (returns_number) reject(form, "duplicate Proc:Returns");
            if (string_option(form, options, "type", prelude) != "Number")
                reject(form, "only a Number result is supported");
            returns_number = true;
        } else if (op == "Proc:Return") {
            if (!returns_number) reject(form, "Proc:Returns must precede Proc:Return");
            if (!args(form).empty()) reject(form, "Proc:Return takes no options");
            const auto count = tilly_form_child_count(form);
            if (count == 1 && payload(form).empty()) {
                function.result = lower_value(tilly_form_child(form, 0), prelude, function);
            } else if (count == 0) {
                auto name = trim(payload(form));
                // Match the interpreter's raw payload normalization, which
                // removes a terminal semicolon after trimming.
                if (name.ends_with(';')) name.remove_suffix(1);
                const auto found = bindings.find(name);
                if (found == bindings.end())
                    reject(form, "Proc:Return requires a local binding or a nested Expr:Eval");
                function.result = found->second;
            } else {
                reject(form, "Proc:Return requires a local binding or a nested Expr:Eval");
            }
            returned = true;
        } else {
            reject(form, "unsupported procedure form '" + std::string(op) + "'");
        }
    }
    if (!returned) reject(definition, "procedure requires Proc:Returns and Proc:Return");
    return function;
}

} // namespace

Function lower(const tilly_forms_t *forms, std::string_view procedure) {
    const auto *declaration = tilly_forms_at(forms, 0);
    if (!declaration) reject(declaration, "expected a G:Declare(Program, ...) form");
    reject_meta(declaration);
    if (head(declaration) != "G:Declare" || tilly_form_child_count(declaration) != 0)
        reject(declaration, "first form must be a G:Declare(Program, ...) manifest");

    Prelude prelude;
    std::string_view preludes = TILLY_PRELUDES;
    while (!preludes.empty()) {
        const auto comma = preludes.find(',');
        const auto name = preludes.substr(0, comma);
        if (!name.empty()) prelude.enable(name, declaration);
        if (comma == preludes.npos) break;
        preludes.remove_prefix(comma + 1);
    }
    const auto declaration_args = args(declaration);
    const auto comma = declaration_args.find(',');
    if (comma == declaration_args.npos || trim(declaration_args.substr(0, comma)) != "Program")
        reject(declaration, "expected G:Declare(Program, type: CLI, specs: YAML)");
    const auto options = parse_options(declaration, declaration_args.substr(comma + 1), {"type", "specs"});
    if (string_option(declaration, options, "type", prelude) != "CLI" ||
        string_option(declaration, options, "specs", prelude) != "YAML")
        reject(declaration, "expected G:Declare(Program, type: CLI, specs: YAML)");

    std::unordered_set<std::string_view> defined;
    std::optional<Function> selected;
    for (std::size_t i = 1; i < tilly_forms_count(forms); ++i) {
        const auto *form = tilly_forms_at(forms, i);
        reject_meta(form);
        const auto op = head(form);
        if (op == "G:Import") {
            const auto name = trim(args(form));
            const auto path = trim(payload(form));
            if (tilly_form_child_count(form) != 0 ||
                !((name == "Proc" && path == "std.imperative.proc") ||
                  (name == "Expr" && path == "std.expr.arithmetic")))
                reject(form, "only canonical Proc and Expr imports are supported");
            prelude.enable(name, form);
        } else if (op == "G:SymbolPack") {
            const auto options = parse_options(form, args(form), {"scope"});
            if (tilly_form_child_count(form) != 0 ||
                !options.contains("scope") || options.at("scope") != "global")
                reject(form, "expected a global standard literal symbol pack");
            const auto path = trim(payload(form));
            if (path == "symbols.literals.booleans") prelude.booleans = true;
            else if (path == "symbols.literals.string") prelude.strings = true;
            else if (path != "symbols.literals.integer")
                reject(form, "only standard literal symbol packs are supported");
        } else if (op == "Proc:Define") {
            if (!prelude.proc) reject(form, "unimported namespace Proc");
            if (!payload(form).empty()) reject(form, "Proc:Define requires nested forms");
            const auto options = parse_options(form, args(form), {"name", "inherit"});
            const auto name = string_option(form, options, "name", prelude);
            if (name.empty()) reject(form, "procedure requires a nonempty name");
            if (options.contains("inherit") && (!prelude.booleans || options.at("inherit") != "false"))
                reject(form, "Proc:Define inheritance is unsupported; omit inherit or use inherit: false");
            if (!defined.insert(name).second)
                reject(form, "duplicate procedure '" + std::string(name) + "'");
            // Validate every definition before dropping it. Their accepted
            // bodies cannot affect another procedure's plan or execution.
            auto lowered = lower_procedure(form, prelude);
            if (name == procedure) selected = std::move(lowered);
        } else if (op == "G:Declare") {
            reject(form, "duplicate G:Declare");
        } else {
            reject(form, "unsupported top-level form '" + std::string(op) + "'");
        }
    }
    if (!selected) throw std::runtime_error("unknown procedure '" + std::string(procedure) + "'");
    return std::move(*selected);
}

} // namespace tilly_aot
