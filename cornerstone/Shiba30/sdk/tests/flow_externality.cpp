#include <shiba30/externality.hpp>
#include <shiba30/flow.hpp>
#include <cassert>

int main() {
    shiba30::session s;
    s.preprocess_virtual("#line 42\n#pragma custom value\n_Pragma(\"marker\")\nint x;\n", {});
    auto ps = shiba30::pragmas(s.current());
    assert(ps.size() == 2);
    assert(ps[0].name == "custom" && ps[0].argument == "value" && ps[0].line == 42);
    assert(ps[1].name == "marker" && ps[1].argument.empty() && ps[1].line == 43);
    s.parse("#pragma ignored\nint x;");
    assert(shiba30::pragmas(s.current()).empty());
    assert(ps[0].name == "custom" && ps[0].argument == "value" && ps[0].line == 42);

    auto t = s.current();
    auto a = t.emit({"a", ""});
    auto b = t.emit({"b", ""});
    auto c = t.emit({"c", ""});
    t.connect(a, b, "next");
    t.connect(b, c, "other");
    t.connect(c, a, "next");
    shiba30::flow_graph g(t);
    assert(g.reachable(a, c) && !g.reachable(a, c, "next"));
    assert(g.reachable(c, b, "next") && g.reachable(a, a));
    assert(!g.reachable(SH_NONE, SH_NONE));
    t.clear_ir();
    assert(g.instructions().size() == 3 && g.reachable(a, c));
}
