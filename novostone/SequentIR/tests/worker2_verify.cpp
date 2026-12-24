#include "../src/worker2_verify.hpp"
#include <functional>
#include <iostream>
#include <stdexcept>

using namespace sequentir;

static void rejects(const std::function<void()>& test) {
    try { test(); } catch (const Error&) { return; }
    throw std::runtime_error("expected verification failure");
}

class CustomBackend final : public Backend {
public:
    void schedule(const Program&, const Target&, Schedule& s) const override {
        s.at("f").at("entry").order = {0, 1, 2};
    }

    void select(const Program&, const Target&, Schedule& s) const override {
        s.at("f").at("entry").selected = {"fused"};
    }

    void allocate(const Program&, Schedule& s) const override {
        s.at("f").at("entry").slots = {{"fused", 4}};
    }

    std::string emit(const Program&, const Target&, const Schedule& s) const override {
        const auto& join = s.at("f").at("entry");
        return std::to_string(join.order.front()) + ":" +
               std::to_string(join.slots.at(join.selected.at(0)));
    }
};

int main() {
    const auto p = parse(
        "sequent 1\n"
        "func f u32\n"
        "join entry x:u32 y:u32\n"
        "cut add x 1 -> a:u32\n"
        "cut mul y 2 -> b:u32\n"
        "cut add a b -> c:u32\n"
        "return c\n"
        "end\n");
    const auto t = target("c");
    const auto b = backend("c");
    auto s = schedule(p, *t);
    b->select(p, *t, s);
    b->allocate(p, s);
    worker2::verify_allocated_schedule(p, *t, s);

    auto bad = s;
    bad["f"]["entry"].selected[0] = "wrong";
    rejects([&] { worker2::verify_allocated_schedule(p, *t, bad); });
    bad = s;
    bad["f"]["entry"].selected.pop_back();
    rejects([&] { worker2::verify_allocated_schedule(p, *t, bad); });
    bad = s;
    bad["f"]["entry"].slots["y"] = bad["f"]["entry"].slots["x"];
    rejects([&] { worker2::verify_allocated_schedule(p, *t, bad); });
    bad = s;
    bad["f"]["entry"].slots.erase("c");
    rejects([&] { worker2::verify_allocated_schedule(p, *t, bad); });
    bad = s;
    bad["f"]["entry"].slots["c"] = bad["f"]["entry"].slot_count;
    rejects([&] { worker2::verify_allocated_schedule(p, *t, bad); });
    bad = s;
    // Whichever independent cut comes first must not overwrite the other
    // cut's still-live input.
    const auto first = bad["f"]["entry"].order[0];
    const auto other = first == 0 ? "y" : "x";
    const auto result = first == 0 ? "a" : "b";
    bad["f"]["entry"].slots[result] = bad["f"]["entry"].slots[other];
    rejects([&] { worker2::verify_allocated_schedule(p, *t, bad); });
    for (const auto* name : {"c", "python"}) {
        const auto source = backend(name);
        const auto source_target = target(name);
        rejects([&] { source->emit(p, *source_target, bad); });
    }
    bad = s;
    bad["f"]["entry"].order = {2, 0, 1};
    rejects([&] { worker2::verify_allocated_schedule(p, *t, bad); });
    bad.erase("f");
    rejects([&] { verify_schedule(p, bad); });
    bad = s;
    bad.at("f").erase("entry");
    rejects([&] { verify_schedule(p, bad); });

    auto alternative = s;
    alternative.at("f").at("entry").selected[0] = "+ /* custom selection */";
    if (b->emit(p, *t, alternative).find("/* custom selection */") == std::string::npos)
        throw std::runtime_error("source emitter ignored custom selection");
    if (compile(p, *t, CustomBackend{}) != "0:4")
        throw std::runtime_error("custom passes did not reach the custom emitter");

    const auto edges = parse(
        "sequent 1\nfunc g u32\njoin entry x:u32 y:u32 b:bool\n"
        "branch b left x | right y\n"
        "join left a:u32\nreturn a\n"
        "join right a:u32\nreturn a\nend\n");
    auto edge_schedule = schedule(edges, *t);
    b->select(edges, *t, edge_schedule);
    b->allocate(edges, edge_schedule);
    worker2::verify_allocated_schedule(edges, *t, edge_schedule);
    edge_schedule["g"]["entry"].slots.erase("y");
    rejects([&] { worker2::verify_allocated_schedule(edges, *t, edge_schedule); });
    std::cout << "worker2 allocation verification passed\n";
}
