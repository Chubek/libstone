#include <kerncc/kerncc.hpp>
#include <cassert>
using namespace millstone::kerncc;
template<class F> void rejects(F f) {
    bool rejected = false;
    try { f(); } catch (const Error&) { rejected = true; }
    assert(rejected);
}
int main() {
    auto p = Parameters::ever_lasting();
    p.limits.bytes = 8;
    std::vector<Filter> fs = {
        {"one", [](const Input& in) { return in.bytes + "1"; }},
        {"two", [](const Input& in) { return in.bytes + "2"; }}
    };
    auto f = apply_filters({"n", "n.h", "abc"}, p, fs);
    assert(f.input.bytes == "abc12" && f.history.size() == 2);
    assert(f.history[0]["name"] == "one" && f.history[1]["name"] == "two");
    assert(f.history[0]["after"] == f.history[1]["before"]);
    p.retain_filter_history = false;
    f = apply_filters({"n", "n.h", "abc"}, p, fs);
    assert(!f.history[0].contains("before"));
    rejects([&] { apply_filters({"n", "n.h", "1234567"}, p, fs); });
    rejects([&] { apply_filters({"n", "n.h", std::string("a\0b", 3)}, p, fs); });
    Compiler c;
    c.add_filter(fs[0]);
    rejects([&] { c.add_filter(fs[0]); });
    c.clear_filters();
    c.add_filter(fs[0]);
}
