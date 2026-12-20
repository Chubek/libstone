#include "../src/tokens.hpp"
#include <cassert>

int main() {
    assert(identifier_key("\\u00e9") == "\xc3\xa9");
    assert(identifier_key("\\u{00E9}") == "\xc3\xa9");
    assert(identifier_key("\\u{3B1}") == identifier_key("\\u03b1"));
    assert(identifier_key("\\U0001f600") == "\xf0\x9f\x98\x80");
    assert(identifier_key("a\\u00E9") == identifier_key("a\xc3\xa9"));

    auto tokens = tokenize("\\u00e9 \xc3\xa9");
    assert(tokens.size() == 2);
    assert(tokens[0].s == "\\u00e9" && tokens[1].s == "\xc3\xa9");
    assert(tokens[0].begin == 0 && tokens[0].end == 6);
    auto braced = tokenize("int \\u{3B1};");
    assert(braced.size() == 3 && braced[1].s == "\\u{3B1}" && braced[1].kind == ident);

    for (auto spelling : {"\\uD800", "\\U00110000", "\\u0041", "\\u0085",
                          "\\u0xyz", "\\u{}", "\\u{xyz}", "\\u{e9",
                          "\\u{d800}", "\\u{110000}", "\\u{100000000}",
                          "\\u{41}"}) {
        bool rejected = false;
        try {
            (void) tokenize(spelling);
        } catch (const std::runtime_error &) {
            rejected = true;
        }
        assert(rejected);
    }
}
