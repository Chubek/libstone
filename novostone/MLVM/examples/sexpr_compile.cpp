#include "LibDSL.hpp"

#include <charconv>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace {

struct Arithmetic : dsl::DSL<Arithmetic, dsl::LanguageSynthesizer> {};

struct Output {
    std::string lua;
    std::string tape;
};

Output lower(const dsl::SExpr &term)
{
    if (term.is_atom && !term.quoted) {
        std::int64_t number;
        const auto *end = term.text.data() + term.text.size();
        const auto parsed = std::from_chars(term.text.data(), end, number);
        if (parsed.ec == std::errc{} && parsed.ptr == end) {
            const auto digits = std::to_string(number);
            const auto lua = number == std::numeric_limits<std::int64_t>::min()
                                 ? "(-9223372036854775807 - 1)" : digits;
            return {lua, "PUSH " + digits + "\n"};
        }
    }

    if (term.is_atom || term.items.size() != 3 ||
        !term.items.front().is_atom || term.items.front().quoted)
        throw std::invalid_argument("expected an integer or a binary arithmetic form");

    const auto &op = term.items.front().text;
    const char *word;
    if (op == "+")
        word = "ADD";
    else if (op == "-")
        word = "SUB";
    else if (op == "*")
        word = "MUL";
    else
        throw std::invalid_argument("unknown arithmetic operator: " + op);

    const auto lhs = lower(term.items[1]);
    const auto rhs = lower(term.items[2]);
    return {"(" + lhs.lua + " " + op + " " + rhs.lua + ")",
            lhs.tape + rhs.tape + word + "\n"};
}

} // namespace

int main(int argc, char **argv)
{
    if (argc != 3 ||
        (std::string_view(argv[1]) != "--lua" && std::string_view(argv[1]) != "--tape")) {
        std::cerr << "usage: mlvm_sexpr_compile (--lua | --tape) EXPRESSION\n";
        return 2;
    }

    try {
        const std::string_view expression = argv[2];
        if (expression.size() > 256)
            throw std::invalid_argument("arithmetic expressions are limited to 256 bytes");
        const auto arithmetic = Arithmetic::synthesize(
            "(language Arithmetic (macro (twice $x) (* 2 $x)))");
        const auto output = lower(arithmetic.expand(expression));
        if (std::string_view(argv[1]) == "--lua")
            std::cout << "return " << output.lua << '\n';
        else
            std::cout << output.tape << "HALT\n";
        return std::cout ? 0 : 1;
    } catch (const std::exception &error) {
        std::cerr << "arithmetic: " << error.what() << '\n';
        return 1;
    }
}
