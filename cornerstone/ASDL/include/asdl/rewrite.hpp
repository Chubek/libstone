#ifndef ASDL_REWRITE_HPP
#define ASDL_REWRITE_HPP
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace asdl::rewrite {
// Generic term representation. A list has an empty atom; a leaf has no children.
struct Term {
    std::string atom;
    std::vector<Term> children;
    bool list = false;
    bool operator==(const Term&) const = default;
};
struct Rule { Term pattern, replacement; };
struct Limits {
    std::size_t nodes=100000, depth=128, steps=10000, rounds=16;
};
// Strict ASCII S-expressions (unquoted atoms). Exactly one term.
Term parse(std::string_view text, Limits limits={});
std::string print(const Term& term, Limits limits={});
std::vector<Rule> rules(std::string_view text, Limits limits={});
Term pattern(const Term& root, const std::vector<Rule>& rules, Limits limits={});
Term egraph(const Term& root, const std::vector<Rule>& rules, Limits limits={});
Term datalog(const Term& root, std::string_view program, Limits limits={});
bool script_available(std::string_view language);
Term script(const Term& root, std::string_view language, std::string_view source, Limits limits={});
}
#endif
