#include "../token_machine.hpp"
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace quoinstone::document;

static void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

static std::string text(std::string_view input) {
    std::string result;
    for (const auto& token : TokenMachine(input).run()) result += token.text;
    return result;
}

int main() {
    try {
        check(text(R"(\def\foo{EXPANDED}\string\foo)") == R"(\foo)",
              "string must not expand its argument");
        check(text(R"(\string\%)") == R"(\%)", "control symbol");
        check(text(R"(\string~)") == "~", "active character");
        check(text(R"(\string{)") == "{", "group token");
        check(text(R"(\edef\x{\string\foo}\x)") == R"(\foo)", "edef");
        check(text(R"(\string é)") == "é", "UTF-8 character");
        const auto tokens = TokenMachine(R"(\string\foo)").run();
        check(tokens.size() == 4, "control word length");
        for (const auto& token : tokens)
            check(token.cat == Cat::other, "string output category");
        const auto unicode = TokenMachine(R"(\string é)").run();
        check(unicode.size() == 1 && unicode[0].cat == Cat::other,
              "UTF-8 scalar is one other token");
        bool rejected = false;
        try { TokenMachine(R"(\string)").run(); }
        catch (const SourceError&) { rejected = true; }
        check(rejected, "missing argument");
        TokenLimits limits;
        limits.output_tokens = 2;
        rejected = false;
        try { TokenMachine(R"(\string\foo)", limits).run(); }
        catch (const SourceError&) { rejected = true; }
        check(rejected, "output limit");
        std::cout << "string tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
