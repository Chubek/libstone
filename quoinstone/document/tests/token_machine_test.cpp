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
        check(text(R"(\countdef\x=7 \let\y\x \countdef\x=8 \y=11 \x=22 \the\y;\the\x)")=="11;22","register alias identity");
        check(text(R"(\countdef\x=7 \x=12 {\countdef\x=8 \x=99 }\the\x)")=="12","scoped register alias");
        check(text(R"(\countdef\x=7 {\global\countdef\x=8 \global\x=29 }\the\x)")=="29","global register alias");
        check(text(R"(\countdef\x=7 \countdef\y=7 \ifx\x\y yes\else no\fi)")=="yes","equal register meanings");
        check(text(R"(\dimendef\x=7 \x=2pt\relax\advance\x by 3pt\relax\the\x)")=="5pt","dimension alias arithmetic");
        check(text(R"(\skipdef\x=7 \x=2pt plus 1fil\relax\the\x)")=="2pt plus 1fil","glue alias");
        check(text(R"(\toksdef\x=7 \toksdef\y=8 \x={A}\y=\x \x={B}\the\y)")=="A","token alias copies list");
        check(text(R"(\ifcase2 A\or B\or C\else D\fi)")=="C","case selection");
        check(text(R"(\ifcase-1 A\or B\else C\fi)")=="C","negative case fallback");
        check(text(R"(\ifcase7 A\or B\fi X)")=="X","missing case fallback");
        check(text(R"(\ifcase1 \ifcase0 A\or B\fi\or yes\or no\else no\fi)")=="yes","nested case skipping");
        check(text(R"(\edef\x{\ifcase1 A\or B\else C\fi}\x)")=="B","case eager expansion");
        check(text(R"(\unless\ifodd-3 no\else yes\fi)")=="yes","negated odd conditional");
        check(text(R"(\def\a{X}\if\a Xyes\else no\fi)")=="yes","character comparison");
        check(text(R"(\ifcat AByes\else no\fi;\ifcat A1bad\else ok\fi)")=="yes;ok","category comparison");
        check(text(R"(\def\one{1}\ifcsname foo\one\endcsname no\else yes\fi\expandafter\def\csname foo\number1\endcsname{OK}\ifcsname foo\one\endcsname\csname foo1\endcsname\fi)")=="yesOK","expanded name query");
        check(text(R"(\def\a{\ifx\next Xyes\else no\fi}\futurelet\next\a X)")=="yesX","futurelet");
        check(text(R"(\number-12;\romannumeral1994;\romannumeral-3;)")=="-12;mcmxciv;;","numeric printing");
        rejects(R"(\iftrue A\or B\fi)");
        rejects(R"(\unless\ifcase1 A\fi)");
        rejects(R"(\edef\x{\ifcase1 A\or B})");
        rejects(R"(\countdef\x=65536)");
        rejects(R"(\romannumeral9223372036854775807)");
        {
            TokenMachine m(R"(\countdef\x=7 \x=123 \let\y\x \toksdef\z=8 \z={hello})");
            m.run();format_io::Writer w;w.raw(format_io::magic);m.dump(w);
            TokenMachine n(R"(\advance\y by 1 \the\x;\the\z)");
            format_io::Reader r(w.bytes);n.load(r);check(r.done(),"v4 format consumed");
            std::string actual;for(auto& t:n.run())actual+=t.text;
            check(actual=="124;hello","v4 typed alias persistence");
        }
        {
            TokenMachine m(R"(\let\a\the\let\b\undefined\count1=17 \toks1={xyz}\newcommand{\test}[1][ok]{#1})");
            m.run();
            format_io::Writer w;w.raw(format_io::magic);m.dump(w);
            TokenMachine n(R"(\a\count1;\ifdefined\b bad\else\the\toks1\fi;\test)");
            w.bytes.replace(0,format_io::magic.size(),"Quoinstone-fmt-3\n");
            format_io::Reader r(w.bytes);n.load(r);check(r.done(),"v3 format consumed");
            std::string actual;for(auto& t:n.run())if(t.cat!=Cat::begin&&t.cat!=Cat::end)actual+=t.text;
            check(actual=="17;xyz;ok","format meaning and token list persistence");
        }
        std::cout << "token machine tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
