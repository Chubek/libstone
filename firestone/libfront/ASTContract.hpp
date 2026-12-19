#pragma once
#include "Common.hpp"

namespace firestone::front {
struct Rule {
    Id min = 0, max = none;
    bool named = false;
    std::function<std::string(const Node &)> check = {};
};
using Contract = std::map<std::string, Rule>;
inline Contract core_contract() {
    Contract c;
    for (auto k : {"name", "param", "import", "bool", "int"})
        c[k] = {0, 0, true};
    for (auto k : {"block", "seq"})
        c[k] = {};
    for (auto k : {"call", "module"})
        c[k] = {0, none, true};
    for (auto k : {"let", "assign"})
        c[k] = {1, 1, true};
    for (auto k : {"add", "sub", "mul", "eq"})
        c[k] = {2, 2};
    for (auto k : {"not", "return", "box", "load", "move", "borrow", "print"})
        c[k] = {1, 1};
    c["string"] = {0, 0};
    c["if"] = {2, 3};
    c["bool"].check = [](const Node &n) {
        return n.text == "true" || n.text == "false" ? "" : "invalid boolean";
    };
    c["int"].check = [](const Node &n) {
        long long value;
        auto end = n.text.data() + n.text.size();
        auto r = std::from_chars(n.text.data(), end, value);
        return r.ec == std::errc{} && r.ptr == end ? "" : "invalid integer";
    };
    c["fn"] = {1, none, true, [](const Node &n) {
                   if (n.children.empty() || n.children.back().kind != "block")
                       return "function needs a block body";
                   for (Id i = 1; i < n.children.size(); ++i)
                       if (n.children[i - 1].kind != "param")
                           return "expected a parameter";
                   return "";
               }};
    return c;
}
} // namespace firestone::front
