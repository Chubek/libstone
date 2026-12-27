#include <shiba30/axiomatics.hpp>
#include <shiba30/call.hpp>
#include <shiba30/intensionality.hpp>
#include <shiba30/loop.hpp>
#include <cassert>

using namespace shiba30;

static void check_loops() {
    session s;
    auto t = s.parse(R"(
        void f(void) {
            while (1) do {} while (0);
            for (;;) {}
            for (int i = 0; i < 2; ++i) {}
            for ([[maybe_unused]]; ; ) {}
        }
    )");
    auto loops = find_loops(t);
    assert(loops.size() == 5);
    assert(loops[0].kind == "while" && t.get(loops[0].test).text == "1");
    assert(loops[0].body == loops[1].id);
    assert(loops[1].kind == "do" && t.get(loops[1].test).text == "0");
    assert(t.get(loops[1].body).kind == "compound");
    assert(t.get(loops[2].init).kind == "for-init" && t.get(loops[2].init).children.empty());
    assert(t.get(loops[2].test).kind == "for-test" && t.get(loops[2].test).children.empty());
    assert(loops[2].increment == SH_NONE);
    assert(t.get(loops[3].init).kind == "declaration");
    assert(t.get(loops[3].test).children.size() == 1);
    assert(t.get(loops[3].increment).kind == "unary");
    assert(t.get(loops[4].init).kind == "empty-declaration");
    assert(!inspect_loop(t, t.root()));

    t.rewrite(loops[3].test, "expression-statement", "");
    assert(!inspect_loop(t, loops[3].id));
    assert(find_loops(t).size() == 4);
}

static void check_calls_and_axioms() {
    session s;
    auto t = s.parse(R"(
        int (f)(void) { return ((g /* callee */))(1, h()) + (*ptr)(2); }
        int outside = g(9);
        int next(void) { return g(); }
    )");
    for (auto tree : {SH_AST, SH_CST}) {
        const auto calls = call_sites(t, tree);
        assert(calls.size() == 5);
        assert(calls[0].caller == "f" && calls[0].callee == "g");
        assert(t.get(calls[0].expression, tree).kind == "group");
        assert(calls[0].arguments.size() == 2);
        assert(t.get(calls[0].arguments[0], tree).kind == "number");
        assert(calls[0].arguments[1] == calls[1].id);
        assert(calls[1].caller == "f" && calls[1].callee == "h" && calls[1].arguments.empty());
        assert(calls[1].function == calls[0].function);
        assert(calls[2].caller == "f" && calls[2].callee.empty());
        assert(calls[3].caller.empty() && calls[3].function == SH_NONE && calls[3].callee == "g");
        assert(calls[4].caller == "next" && calls[4].function != calls[0].function);

        const auto violations = axiomatics{}
            .add({"first", [](sh_id, const node& n) { return n.kind != "call"; }})
            .add({"second", [](sh_id, const node& n) { return n.kind != "call"; }})
            .check(t, tree);
        assert(violations.size() == 2 * calls.size());
        for (size_t i = 0; i < calls.size(); ++i) {
            assert(violations[2 * i].name == "first" && violations[2 * i].id == calls[i].id);
            assert(violations[2 * i + 1].name == "second" && violations[2 * i + 1].id == calls[i].id);
        }
    }
}

static void check_syntax_comparison() {
    session a, b;
    auto x = a.parse("int f(void) { return g(1, 2); }");
    auto y = b.parse("/* offsets differ */ int f(void) { return g(1, 2); }");
    assert(syntactically_equal(x, x.root(), y, y.root()));
    assert(!syntactically_equal(x, x.root(SH_CST), y, y.root(SH_CST), SH_CST));
    y = b.parse("int f(void) { return g(1, 2); }");
    assert(syntactically_equal(x, x.root(SH_CST), y, y.root(SH_CST), SH_CST));
    y = b.parse("int f(void) { return g(2, 1); }");
    assert(!syntactically_equal(x, x.root(), y, y.root()));
}

int main() {
    check_loops();
    check_calls_and_axioms();
    check_syntax_comparison();
}
