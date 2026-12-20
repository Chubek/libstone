// Standalone build: c++ -std=c++20 -Icornerstone/Shiba30/include
// cornerstone/Shiba30/tests/condition_standalone.cpp -o /tmp/opencode/condition-test
#include "../src/condition.hpp"
#include <cassert>

static Token tok(const char *text, Kind kind = punct) {
    return {text, kind, 0, 0, 1, false, {}};
}

static uint64_t eval(std::initializer_list<Token> tokens) {
    Tokens t(tokens);
    return pp::Condition(t).eval();
}

static void invalid(const char *text, bool character = false) {
    bool threw = false;
    try {
        pp::constant(text, character);
    } catch (const std::runtime_error &) {
        threw = true;
    }
    assert(threw);
}

int main() {
    assert(eval({tok("-"), tok("1", number), tok("<"), tok("1U", number)}) == 0);
    assert(eval({tok("0", number), tok("?"), tok("1U", number), tok(":"),
                 tok("-"), tok("1", number), tok("<"), tok("0", number)}) == 1);
    assert(eval({tok("("), tok("1", number), tok("?"), tok("-"), tok("1", number),
                 tok(":"), tok("0U", number), tok(")"), tok(">"), tok("0", number)}) == 1);
    assert(eval({tok("0", number), tok("&&"), tok("("), tok("1", number), tok("/"),
                 tok("0", number), tok(")")}) == 0);
    assert(eval({tok("1", number), tok("||"), tok("("), tok("1", number), tok("<<"),
                 tok("64", number), tok(")")}) == 1);
    assert(pp::constant("0xffffffffffffffff").uns);
    assert(!pp::constant("0x7fff'ffff'ffff'ffffwb").uns);
    assert(pp::constant("0xffffffffffffffffuwb").uns);
    assert(pp::constant("'\\n'", true).bits == '\n');
    assert(pp::constant("u'\\u00e9'", true).bits == 0xe9);
    assert(pp::constant("U'\\U0001f600'", true).bits == 0x1f600);
    assert(pp::constant("u8'\\xFF'", true).bits == 255);
    assert(pp::constant("'\\o{101}'", true).bits == 'A');
    invalid("18446744073709551615");
    invalid("0xffffffffffffffffwb");
    invalid("1lL");
    invalid("1wB");
    invalid("1'2'");
    invalid("'\\q'", true);
    invalid("u8'\\u00e9'", true);
    invalid("u'ab'", true);
    invalid("'\\x100'", true);
}
