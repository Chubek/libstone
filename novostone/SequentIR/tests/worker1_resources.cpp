#include "sequentir/ir.hpp"
#include <cassert>
#include <functional>
#include <string>

using namespace sequentir;

static void rejects(const std::function<void()>& f) {
    bool rejected = false;
    try { f(); } catch (const Error&) { rejected = true; }
    assert(rejected);
}

int main() {
    const std::string source =
        "sequent 1\n"
        "func f u32\n"
        "join entry r:lin:u32 b:bool\n"
        "branch b yes r | no r\n"
        "join yes x:lin:u32\n"
        "cut release x -> y:u32\n"
        "return y\n"
        "join no x:lin:u32\n"
        "cut copy x -> z:lin:u32\n"
        "cut release z -> y:u32\n"
        "return y\n"
        "end\n";
    auto p = parse(source);
    assert(evaluate(p, "f", {42, 0}) == 42);
    assert(evaluate(p, "f", {42, 1}) == 42);
    assert(serialize(parse(serialize(p))) == serialize(p));
    fold_constants(p);
    assert(evaluate(p, "f", {42, 0}) == 42);
    assert(evaluate(p, "f", {42, 1}) == 42);

    rejects([] { parse(
        "sequent 1\nfunc f u32\njoin entry x:lin:u32 b:bool\n"
        "branch b yes x | no\njoin yes y:lin:u32\n"
        "cut release y -> v:u32\nreturn v\njoin no\nreturn 0\nend\n"); });
    rejects([] { parse(
        "sequent 1\nfunc f u32\njoin entry x:aff:u32\n"
        "cut release x -> a:u32\ncut release x -> b:u32\nreturn a\nend\n"); });
    rejects([] { parse(
        "sequent 1\nfunc f u32\njoin entry x:lin:u32\n"
        "jump next x x\njoin next a:lin:u32 b:lin:u32\n"
        "cut release a -> c:u32\ncut release b -> d:u32\nreturn c\nend\n"); });
    rejects([] { parse(
        "sequent 1\nfunc f lin:u32\njoin entry x:aff:u32\nreturn x\nend\n"); });

    auto ret = parse("sequent 1\nfunc f u32\njoin entry\nreturn 1\nend\n");
    ret.functions[0].joins[0].exit.yes = {"hidden", {{"1"}}};
    rejects([&] { verify(ret); });
    rejects([&] { serialize(ret); });
    rejects([&] { fold_constants(ret); });

    auto jump = parse("sequent 1\nfunc f u32\njoin entry\njump next\n"
                      "join next\nreturn 1\nend\n");
    jump.functions[0].joins[0].exit.value = {"true"};
    rejects([&] { verify(jump); });
    jump.functions[0].joins[0].exit.value = {};
    jump.functions[0].joins[0].exit.no = {"hidden", {}};
    rejects([&] { verify(jump); });
}
