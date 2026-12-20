// Standalone: c++ -std=c++20 -Iinclude -I../../firestone tests/macros.cpp src/tokens.cpp -o /tmp/opencode/shiba-macros && /tmp/opencode/shiba-macros
#include "../src/macros.hpp"
#include <cassert>

static bool rejected(pp::Macros &macros, string_view definition) {
    try {
        macros.define(tokenize(definition));
        return false;
    } catch (const std::runtime_error &) {
        return true;
    }
}

int main() {
    pp::Macros macros;
    assert(pp::spell(macros.expand(tokenize("__STDC_UTF_16__ __STDC_UTF_32__"))) == "1 1");
    auto date = macros.expand(tokenize("__DATE__"));
    auto time = macros.expand(tokenize("__TIME__"));
    assert(date.size() == 1 && date[0].s.size() == 13 && date[0].s[4] == ' ' &&
           date[0].s[7] == ' ');
    assert(time.size() == 1 && time[0].s.size() == 10 && time[0].s[3] == ':' &&
           time[0].s[6] == ':');
    macros.define(tokenize("EMPTY"));
    macros.define(tokenize("M (1)"));
    macros.define(tokenize("M/**/(1)"));
    assert(rejected(macros, "BAD+1"));
    assert(rejected(macros, "__VA_ARGS__ 1"));
    assert(rejected(macros, "__VA_OPT__ 1"));

    macros.define(tokenize("F(x) x + x"));
    macros.define(tokenize("F(x)  x  +\t x"));
    assert(rejected(macros, "F(x) x+x"));
    assert(rejected(macros, "F(y) y + y"));
    macros.define(tokenize("N 1"));
    assert(rejected(macros, "N 2"));

    macros.define(tokenize("V(x,...) x __VA_OPT__(+ __VA_ARGS__)"));
    assert(pp::spell(macros.expand(tokenize("V(1)"))) == "1");
    assert(pp::spell(macros.expand(tokenize("V(1,2)"))) == "1 + 2");
    macros.define(tokenize("S(x) #x"));
    assert(pp::spell(macros.expand(tokenize("S(a   b)"))) == "\"a b\"");

    macros.define(tokenize("\\u00e9 42"));
    assert(macros.defined("é") && macros.defined("\\U000000e9"));
    assert(pp::spell(macros.expand(tokenize("é \\U000000e9"))) == "42 42");
    assert(rejected(macros, "é 43"));
    assert(macros.undefine("\\U000000e9") && !macros.defined("é"));

    macros.define(tokenize("PARAM(é) \\u00e9"));
    assert(pp::spell(macros.expand(tokenize("PARAM(123)"))) == "123");
    macros.define(tokenize("CAT(é) \\u00e9 ## x"));
    assert(pp::spell(macros.expand(tokenize("CAT(a)"))) == "ax");
    macros.define(tokenize("STR(é) #\\u00e9"));
    assert(pp::spell(macros.expand(tokenize("STR(\\u00e9)"))) == "\"\\u00e9\"");
    assert(rejected(macros, "DUP(é,\\u00e9) 1"));
    macros.define(tokenize("é \\u00e9"));
    assert(pp::spell(macros.expand(tokenize("é"))) == "\\u00e9");
    macros.define(tokenize("CYCLE(é) \\u00e9"));
    assert(pp::spell(macros.expand(tokenize("CYCLE(CYCLE(7))"))) == "7");
}
