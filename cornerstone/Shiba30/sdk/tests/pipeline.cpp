#include <shiba30/sdk.hpp>
#include <iostream>
using namespace shiba30;

int main() try {
    string phases;
    bool reject = true;
    session s;
    s.on(SH_ANALYZE, [&](translation t) {
        if (reject) throw error("rejected by analysis");
        if (t.root() == SH_NONE) throw error("missing AST");
        phases += 'A';
    }).on(SH_TRANSFORM, [&](translation) {
        phases += 'T';
    }).on(SH_ADAPT, [&](translation t) {
        if (t.instructions().empty()) throw error("empty IR");
        phases += 'I';
    });
    try {
        s.compile("int x;");
        return 1;
    } catch (const error& e) {
        if (string_view(e.what()).find("rejected by analysis") == string_view::npos) throw;
    }
    reject = false;
    auto json = s.compile("int x;", "x.c", {.target = "graph"});
    if (json.empty() || phases != "ATI") return 1;
    s.hook(SH_FORMAT, "binarytest", [](translation, request) { return string("a\0b", 3); });
    auto bytes = s.compile("int y;", "y.c", {.format = "binarytest"});
    if (bytes != string("a\0b", 3) || phases != "ATIAT") return 1;
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
