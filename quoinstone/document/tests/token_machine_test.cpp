#include "../token_machine.hpp"
#include "../format_io.hpp"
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

        check(text(R"(\def\sign{- }\count0=-\sign-+ 12 \the\count0)") == "-12", "chained expanded signs");
        check(text(R"(\count0=-7 \count1=+- -\count0 \the\count1)") == "-7", "chained signs before register");
        check(text(R"(\count'10="2A \advance\count8 by -'12 \the\count"8)") == "32", "radix literals in register index, assignment and arithmetic");
        check(text(R"(\def\hex{"}\count0=\hex 2A!\the\count0)") == "!42", "expanded radix marker preserves following token");
        check(text(R"(\ifnum"FF='377 yes\else no\fi)") == "yes", "radix literals in numeric comparison");
        check(text(R"(\edef\value{\the\numexpr"10+'10*--2\relax}\value)") == "32", "radix literals and signs in expanded expression");
        check(text(R"(\def\empty{}\edef\value{\the\numexpr12\empty}\value)") == "12", "empty macro before end of expanded expression");
        check(text(R"(\def\A{ignored}\count0=`\A \count1=`\{ \count2=`} \the\count0;\the\count1;\the\count2)") == "65;123;125",
              "backtick constants consume raw characters and control symbols");
        check(text(R"(\count0=`\🙂!\the\count0)") == "!128578", "backtick Unicode scalar preserves following token");
        check(text(R"(\count0=-"8000000000000000 \the\count0)") == "-9223372036854775808", "minimum count in hexadecimal");
        check(text(R"(\count0='777777777777777777777 \the\count0)") == "9223372036854775807", "maximum count in octal");
        rejects(R"(\count0='8)");
        rejects(R"(\count0="a)");
        rejects(R"(\count0=")");
        rejects(R"(\count0=`\word)");
        rejects(R"(\count0=`)");
        rejects(R"(\count0="8000000000000000)");
        rejects(R"(\count0=-"8000000000000001)");
        rejects(R"(\catcode`1=11 \count0=1)");
        check(text(R"(\ifdefined\count YES\else NO\fi)")=="YES","primitive defined");
        check(text(R"(\let\foo\undefined\ifdefined\foo YES\else NO\fi)")=="NO","undefined alias");
        check(text(R"(\let\say\the\count0=42 \say\count0)")=="42","primitive alias");
        check(text(R"(\let\saved\the\def\the{X}\count0=7 \saved\count0\the)")=="7X","alias snapshots primitive meaning");
        check(text(R"({\let\count\undefined\ifdefined\count bad\else ok\fi}\ifdefined\count yes\fi)")=="okyes","local undefined shadow");
        check(text(R"(\let\a\undefined\ifx\a\b yes\else no\fi)")=="yes","ifx undefined equality");
        check(text(R"(\def\a{A}\edef\b{\iftrue\a\else B\fi}\def\a{Z}\b)")=="A","conditional eager expansion");
        check(text(R"(\let\a=A\a)")=="A","character meaning");
        check(text(R"(\newcommand{\a}[2][default]{#1:#2}\a{B};\a[X]{Y})")=="default:B;X:Y","optional defaults");
        check(text(R"(\toks0={A}{\toks0={B}\the\toks0}\the\toks0)")=="BA","scoped token registers");
        {
            TokenMachine m(R"(\let\a\the\let\b\undefined\count1=17 \toks1={xyz}\newcommand{\test}[1][ok]{#1})");
            m.run();
            format_io::Writer w;w.raw(format_io::magic);m.dump(w);
            TokenMachine n(R"(\a\count1;\ifdefined\b bad\else\the\toks1\fi;\test)");
            format_io::Reader r(w.bytes);n.load(r);check(r.done(),"format consumed");
            std::string actual;for(auto& t:n.run())if(t.cat!=Cat::begin&&t.cat!=Cat::end)actual+=t.text;
            check(actual=="17;xyz;ok","format meaning and token list persistence");
        }
        std::cout << "token machine tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
