#include "sequentir/scheduling.hpp"
#include "../src/worker2_verify.hpp"
#include <iostream>
#include <stdexcept>

using namespace sequentir;

static void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    auto t = target("c");
    auto b = backend("c");
    const auto p = parse(
        "sequent 1\nfunc f u32\njoin entry x:u32 y:u32\n"
        "cut add x x -> dead:u32\n"
        "cut mul y 2 -> a:u32\n"
        "cut mul a 2 -> out:u32\nreturn out\nend\n");
    auto s = schedule_low_pressure(p, *t);
    check(s.at("f").at("entry").order == std::vector<std::size_t>({0, 1, 2}),
          "last repeated use and unused result should be preferred");
    check(schedule(p, *t).at("f").at("entry").order.front() == 1,
          "test must exercise a different scheduling choice");
    b->select(p, *t, s);
    b->allocate(p, s);
    worker2::verify_allocated_schedule(p, *t, s);
    check(!b->emit(p, *t, s).empty(), "emission failed");

    const auto effects = parse(
        "sequent 1\nextern ext u32 ext_native m ext_native u32\n"
        "func f u32\njoin entry x:u32\n"
        "cut call.ext x -> a:u32\ncut call.ext x -> b:u32\n"
        "cut add a b -> c:u32\nreturn c\nend\n");
    auto es = schedule_low_pressure(effects, *t);
    check(es.at("f").at("entry").order == std::vector<std::size_t>({0, 1, 2}),
          "effect order changed");
    b->select(effects, *t, es);
    b->allocate(effects, es);
    worker2::verify_allocated_schedule(effects, *t, es);

    const auto branches = parse(
        "sequent 1\nfunc f u32\njoin entry x:u32 y:u32 b:bool\n"
        "cut add x x -> a:u32\ncut add y 1 -> c:u32\n"
        "branch b left a | right c\n"
        "join left v:u32\nreturn v\njoin right v:u32\nreturn v\nend\n");
    auto bs = schedule_low_pressure(branches, *t);
    b->select(branches, *t, bs);
    b->allocate(branches, bs);
    worker2::verify_allocated_schedule(branches, *t, bs);
    check(bs.at("f").at("left").order.empty(), "empty join not represented");

    auto invalid = p;
    invalid.functions[0].joins[0].cuts[0].args[0].text = "undefined";
    bool rejected = false;
    try { (void)schedule_low_pressure(invalid, *t); }
    catch (const Error&) { rejected = true; }
    check(rejected, "invalid IR accepted");
    std::cout << "pressure scheduler tests passed\n";
}
