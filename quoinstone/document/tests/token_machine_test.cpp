#include "../token_machine.hpp"
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace quoinstone::document;

static void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

static std::string text(std::string_view input) {
    std::string result;
    for (const auto& token : TokenMachine(input).run())
        if (token.cat != Cat::begin && token.cat != Cat::end)
            result += token.text;
    return result;
}

static void rejects(std::string_view input) {
    try { TokenMachine(input).run(); }
    catch (const SourceError&) { return; }
    throw std::runtime_error("expected SourceError for " + std::string(input));
}

int main() {
    try {
        check(text(R"(\count0=7 {\count0=4 \multiply\count0 by -3 \the\count0;}\the\count0)") == "-12;7", "local arithmetic");
        check(text(R"(\count0=7 {\count0=4 {\global\multiply\count0 by 3 }\the\count0;}\the\count0)") == "12;12", "global arithmetic clears all local saves");
        check(text(R"(\count0=-7 \divide\count0 by 3 \the\count0)") == "-2", "division truncates toward zero");
        check(text(R"(\count0=1 \begingroup\count0=2 \endgroup\the\count0)") == "1", "explicit local scope");
        check(text(R"(\def\x{a}{\def\x{b}{\global\def\x{c}}\x}\x)") == "cc", "global macro assignment");
        check(text(R"(\catcode`@=11 {\catcode`@=12 }\def\foo@bar{ok}\foo@bar)") == "ok", "local catcode restoration");
        check(text(R"({\catcode`@=12 {\global\catcode`@=11 }\gdef\foo@bar{ok}\foo@bar}\foo@bar)") == "okok", "global catcode clears local saves");
        check(text(R"(\count0=-3 \multiply\count0 by -2 \the\count0)") == "6", "negative multiplication");
        rejects(R"({\endgroup})");
        rejects(R"(\begingroup})");
        rejects(R"(\global\relax\count0=1)");
        rejects(R"(\global\iftrue\fi\count0=1)");
        rejects(R"(\count0=1 \divide\count0 by 0)");
        rejects(R"(\count0=-9223372036854775808 \divide\count0 by -1)");
        rejects(R"(\count0=9223372036854775807 \advance\count0 by 1)");
        rejects(R"(\count0=-9223372036854775808 \multiply\count0 by -1)");
        rejects(R"(\count0=9223372036854775807 \multiply\count0 by 2)");
        rejects(R"(\count0=-4611686018427387905 \multiply\count0 by -2)");
        rejects(R"(\multiply count0 by 2)");
        rejects(R"(\def\x{#1})");
        rejects(R"(\def\x#1{#2})");
        rejects(R"(\newcommand{\x}[1]{#2})");
        rejects(R"(\iftrue\setbox0=\hbox{\fi\iftrue}\fi)");
        rejects(R"(\iftrue\setbox0=\hbox{\else\fi\iftrue}\fi)");
        rejects(R"(\setbox0=\hbox{\endgroup\begingroup})");
        check(text(R"(\iftrue\setbox0=\hbox{\iftrue ok\fi}\box0\fi)") == "hboxok", "nested box conditional");
        check(text(R"(\def\x{##}\x)") == "#", "escaped parameter");
        std::cout << "token machine tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
