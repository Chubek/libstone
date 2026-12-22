#ifdef NDEBUG
#undef NDEBUG
#endif
#include "hyphenation.h"
#include <cassert>
#include <vector>

int main() {
    quotex::Hyphenator h;
    assert(h.load_patterns("en", "hy1phen .ab1cd ab2cd"));
    assert((h.hyphenate("hyphen") == std::vector<int>{2}));
    assert(h.hyphenate("abcd").empty()); // even weight inhibits odd weight
    assert(!h.load_patterns("en", "hy1phen \\patterns{x}"));
    assert(!h.load_patterns("en", "ab1cd/x=y"));
    assert((h.hyphenate("hyphen") == std::vector<int>{2})); // atomic failure
    assert(h.load_patterns("fr", "é1cole"));
    h.set_min_left(1);
    h.set_min_right(1);
    assert((h.hyphenate("école", "fr") == std::vector<int>{2}));
    assert(h.hyphenate("école", "en").empty());
    h.enable_unicode(false);
    assert(h.hyphenate("école", "fr").empty());
    h.enable_unicode(true);
    h.set_min_left(2);
    assert(h.hyphenate("école", "fr").empty());
    h.set_exception("école", {2});
    assert((h.hyphenate("école", "fr") == std::vector<int>{2}));
    assert(h.hyphenate(std::string("hy\0phen", 7), "en").empty());
}
