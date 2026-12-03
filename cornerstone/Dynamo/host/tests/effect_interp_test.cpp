// A08 standalone test: generic effect system + executable IR semantics.
// Compiles in ISOLATION against <dynamo/semantic.hpp> + <dynamo/effect_interp.hpp>:
//   cd $DYN && g++ -std=c++20 -O1 -Wall -Wextra -I host/include
//        host/tests/effect_interp_test.cpp -o /tmp/a08_test && /tmp/a08_test

#include <dynamo/effect_interp.hpp>

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using dynamo::sem::Budget;
using dynamo::sem::Effect;
using dynamo::sem::EffectSet;
using dynamo::sem::Op;
using dynamo::sem::OperationDecl;
using dynamo::sem::SemanticModel;
using dynamo::sem::SemExpr;
using dynamo::sem::Value;
using dynamo::sem::e_bin;
using dynamo::sem::e_call;
using dynamo::sem::e_const;
using dynamo::sem::e_load;
using dynamo::sem::e_poison;
using dynamo::sem::e_seq;
using dynamo::sem::e_state_read;
using dynamo::sem::e_state_write;
using dynamo::sem::e_store;
using dynamo::sem::e_trap;
using dynamo::sem::e_undef;
using dynamo::sem::e_var;
using dynamo::sem::t_int;
namespace a08 = dynamo::sem::a08;

static int g_pass = 0;
static int g_fail = 0;

static void check(bool cond, const std::string& label) {
    if (cond) {
        ++g_pass;
        std::printf("PASS %s\n", label.c_str());
    } else {
        ++g_fail;
        std::printf("FAIL %s\n", label.c_str());
    }
}

static std::string load_dialect() {
    // cwd is $DYN when run via the documented command. Include a couple of
    // fallbacks so the test is robust to a different working directory.
    const char* paths[] = {
        "examples/09-wave-dialect/dialect.sem.json",
        "../examples/09-wave-dialect/dialect.sem.json",
        "/mnt/nvme/dynamo-wt/run-20261203-090625-1460716/A08/cornerstone/Dynamo/examples/09-wave-dialect/dialect.sem.json",
    };
    for (const char* p : paths) {
        std::ifstream f(p);
        if (!f.good()) continue;
        std::stringstream ss;
        ss << f.rdbuf();
        return ss.str();
    }
    return {};
}

static Value V(std::uint64_t bits, unsigned width) { return Value{bits, width}; }

int main() {
    std::string text = load_dialect();
    check(!text.empty(), "dialect.sem.json loaded");
    if (text.empty()) {
        std::printf("FATAL: cannot locate examples/09-wave-dialect/dialect.sem.json\n");
        return 1;
    }

    SemanticModel model = SemanticModel::from_json(text);
    check(model.size() == 11, "wave model has 11 operations");

    Budget B;  // generous default budget

    // ---- Pure arithmetic (modular 2^32) ----------------------------------
    {
        auto o = a08::interpret(model, "wadd",
                                {{"a", V(0xFFFFFFFFULL, 32)}, {"b", V(2, 32)}}, B);
        check(o.result.defined && o.result.value.bits == 1 &&
                  o.result.value.width == 32,
              "wadd 0xFFFFFFFF + 2 == 1 (mod 2^32), width 32");
        check(o.terminated && !o.trapped, "wadd terminated, not trapped");
    }
    {
        auto o = a08::interpret(model, "wneg", {{"x", V(5, 32)}}, B);
        check(o.result.defined && o.result.value.bits == 0xFFFFFFFBULL,
              "wneg 5 == 0xFFFFFFFB (modular neg)");
        check(o.terminated && !o.trapped, "wneg terminated, not trapped");
    }

    // ---- Observable memory, aliasing, load-after-store -------------------
    {
        auto o = a08::interpret(model, "wstore",
                                {{"addr", V(4, 32)}, {"val", V(99, 32)}}, B);
        check(o.memory.count(4) && o.memory.at(4) == 99,
              "wstore -> observable memory[4] == 99");
        check(o.terminated && !o.trapped, "wstore terminated");

        // Aliasing: a second store to the SAME address overwrites (last wins).
        auto o2 = a08::interpret(model, "wstore",
                                 {{"addr", V(4, 32)}, {"val", V(77, 32)}}, B,
                                 o.memory, o.slots);
        check(o2.memory.at(4) == 77,
              "aliasing: two stores to addr 4 -> memory[4] == 77 (last write wins)");

        // Load after seeding memory from the prior outcome.
        auto o3 = a08::interpret(model, "wload", {{"addr", V(4, 32)}}, B,
                                 o2.memory, o2.slots);
        check(o3.result.defined && o3.result.value.bits == 77,
              "wload after seeding memory -> returns 77");

        // A different address is a distinct cell (no false aliasing).
        auto o4 = a08::interpret(model, "wload", {{"addr", V(8, 32)}}, B,
                                 o2.memory, o2.slots);
        check(o4.result.defined && o4.result.value.bits == 0,
              "wload at distinct addr 8 -> 0");
    }

    // ---- Trap ------------------------------------------------------------
    {
        auto o = a08::interpret(model, "wtrap", {}, B);
        check(o.trapped, "wtrap -> trapped == true");
        check(!o.terminated, "wtrap -> no normal termination");
    }

    // ---- Budget exhaustion (no UB) ---------------------------------------
    {
        Budget tiny;
        tiny.max_steps = 1;
        auto o = a08::interpret(model, "wadd",
                                {{"a", V(10, 32)}, {"b", V(20, 32)}}, tiny);
        check(!o.terminated, "tiny budget -> terminated == false (cut off, no UB)");
        check(!o.trapped, "tiny budget -> trapped == false");
        check(o.steps <= tiny.max_steps + 1, "tiny budget -> steps bounded by budget");
    }

    // ---- Select / Zext ---------------------------------------------------
    {
        auto t = a08::interpret(model, "wselect",
                                {{"cond", V(1, 1)},
                                 {"t", V(0xAAAAAAAAULL, 32)},
                                 {"f", V(0xBBBBBBBBULL, 32)}}, B);
        check(t.result.defined && t.result.value.bits == 0xAAAAAAAAULL &&
                  t.result.value.width == 32,
              "wselect cond=1 picks the 32-bit true branch");
        auto f = a08::interpret(model, "wselect",
                                {{"cond", V(0, 1)},
                                 {"t", V(0xAAAAAAAAULL, 32)},
                                 {"f", V(0xBBBBBBBBULL, 32)}}, B);
        check(f.result.defined && f.result.value.bits == 0xBBBBBBBBULL &&
                  f.result.value.width == 32,
              "wselect cond=0 picks the 32-bit false branch");
    }
    {
        auto o = a08::interpret(model, "wzext", {{"x", V(0xFFFFFFFFULL, 32)}}, B);
        check(o.result.defined && o.result.value.width == 64,
              "wzext result width == 64");
        check(o.result.value.bits == 0xFFFFFFFFULL,
              "wzext zero-extends (no sign bits) -> 0xFFFFFFFF");
    }

    // ---- infer_effects: DERIVED from semantics tree ----------------------
    {
        auto fx = [&](const char* name) -> EffectSet {
            return a08::infer_effects(model.find(name)->semantics);
        };
        check(fx("wload").has(Effect::ReadsMemory),
              "infer_effects(wload) has ReadsMemory");
        check(fx("wstore").has(Effect::WritesMemory),
              "infer_effects(wstore) has WritesMemory");
        check(fx("wtrap").has(Effect::MayTrap),
              "infer_effects(wtrap) has MayTrap");
        check(fx("wadd").has(Effect::Pure) && fx("wadd").pure(),
              "infer_effects(wadd) is Pure");

        // General derivation (not tied to the wave dialect): StateRead/Write/Call.
        check(a08::infer_effects(e_state_read("slotA", 32)).has(Effect::StateRead),
              "infer_effects(StateRead) -> StateRead");
        check(a08::infer_effects(e_state_write("slotB", e_const(7, 32)))
                  .has(Effect::StateWrite),
              "infer_effects(StateWrite) -> StateWrite");
        check(a08::infer_effects(e_call("ext", {e_const(1, 32)}))
                  .has(Effect::External),
              "infer_effects(Call) -> External");

        // Recursive tree walk: effects accumulate through composite expressions.
        SemExpr composite = e_seq({e_load(32, e_const(4, 32)),
                                   e_store(e_const(4, 32), e_const(9, 32))});
        EffectSet ef = a08::infer_effects(composite);
        check(ef.has(Effect::ReadsMemory) && ef.has(Effect::WritesMemory),
              "infer_effects walks the WHOLE tree (Load+Store accumulate)");
    }

    // ---- compare_effects: match + EXPOSE the declared/inferred mismatch ---
    {
        auto cmp = [&](const char* name) {
            auto c = a08::compare_effects(*model.find(name));
            std::printf("INFO compare_effects(%s): %s\n", name, c.to_string().c_str());
            return c;
        };
        check(cmp("wadd").match, "compare_effects(wadd): declared == inferred (Pure)");
        check(cmp("wstore").match,
              "compare_effects(wstore): declared == inferred (WritesMemory)");
        check(cmp("wtrap").match,
              "compare_effects(wtrap): declared == inferred (MayTrap)");

        // wload DECLARES ReadsMemory+MayTrap but its bare (Load ...) node only
        // yields ReadsMemory -> EXPOSE the conservative declaration mismatch.
        auto wl = cmp("wload");
        check(!wl.match && !wl.declared_only.empty(),
              "EXPOSED mismatch: wload declared effects exceed derived effects");
        bool has_maytrap = false;
        for (auto e : wl.declared_only)
            if (e == Effect::MayTrap) has_maytrap = true;
        check(has_maytrap,
              "EXPOSED mismatch detail: the undeclared-by-tree effect is MayTrap");
    }

    // ---- definedness_preserved ------------------------------------------
    {
        check(a08::definedness_preserved(e_bin(Op::Add, e_var("a", 32), e_var("b", 32))),
              "definedness_preserved(pure add) == true");
        check(a08::definedness_preserved(model.find("wadd")->semantics),
              "definedness_preserved(wadd semantics) == true");
        check(!a08::definedness_preserved(e_trap()),
              "definedness_preserved(Trap) == false");
        check(!a08::definedness_preserved(e_undef(32)),
              "definedness_preserved(Undef) == false");
        check(!a08::definedness_preserved(e_poison(32)),
              "definedness_preserved(Poison) == false");
        check(!a08::definedness_preserved(e_seq({e_const(0, 32), e_trap()})),
              "definedness_preserved detects a nested reachable Trap");
        check(!a08::definedness_preserved(
                  e_bin(Op::UDiv, e_var("a", 32), e_var("b", 32))),
              "definedness_preserved(div by variable divisor) == false");
        check(a08::definedness_preserved(
                  e_bin(Op::UDiv, e_var("a", 32), e_const(2, 32))),
              "definedness_preserved(div by nonzero const) == true");
    }

    // ---- Division-by-zero traps (no UB); derived custom model ------------
    {
        SemanticModel m("divtest");
        OperationDecl d;
        d.name = "divz";
        d.operands = {{"a", t_int(32)}, {"b", t_int(32)}};
        d.results = {{"r", t_int(32)}};
        d.effects.add(Effect::Pure);
        d.semantics = e_bin(Op::UDiv, e_var("a", 32), e_var("b", 32));
        m.add_operation(d);
        auto o = a08::interpret(m, "divz", {{"a", V(10, 32)}, {"b", V(0, 32)}}, B);
        check(o.trapped && !o.terminated,
              "division-by-zero traps (no UB): trapped==true, terminated==false");
        check(!a08::definedness_preserved(d.semantics),
              "definedness_preserved(divz semantics) == false");
    }

    // ---- State slots + sequencing (observable named state) ---------------
    {
        SemanticModel m("statecall");
        OperationDecl sg;
        sg.name = "setget";
        sg.operands = {{"v", t_int(32)}};
        sg.results = {{"r", t_int(32)}};
        sg.semantics = e_seq({e_state_write("s", e_var("v", 32)),
                              e_state_read("s", 32)});
        m.add_operation(sg);
        auto o = a08::interpret(m, "setget", {{"v", V(42, 32)}}, B);
        check(o.result.defined && o.result.value.bits == 42,
              "Seq(StateWrite,StateRead): result == 42");
        check(o.slots.count("s") && o.slots.at("s") == 42,
              "observable slot s == 42");
        EffectSet ef = a08::infer_effects(sg.semantics);
        check(ef.has(Effect::StateRead) && ef.has(Effect::StateWrite),
              "infer_effects(setget): StateRead + StateWrite");
    }

    // ---- Calls executed through the model (external / indirect effects) --
    {
        SemanticModel m("calls");
        OperationDecl inc;
        inc.name = "inc";
        inc.operands = {{"x", t_int(32)}};
        inc.results = {{"r", t_int(32)}};
        inc.semantics = e_bin(Op::Add, e_var("x", 32), e_const(1, 32));
        m.add_operation(inc);
        OperationDecl ci;
        ci.name = "callinc";
        ci.operands = {{"y", t_int(32)}};
        ci.results = {{"r", t_int(32)}};
        ci.semantics = e_call("inc", {e_var("y", 32)});
        ci.effects.add(Effect::External);
        m.add_operation(ci);
        auto o = a08::interpret(m, "callinc", {{"y", V(9, 32)}}, B);
        check(o.result.defined && o.result.value.bits == 10,
              "Call executes callee declaration: 9 -> 10");
        check(o.terminated && !o.trapped, "callinc terminated, not trapped");
        check(a08::infer_effects(ci.semantics).has(Effect::External),
              "infer_effects(callinc) -> External");
        check(a08::may_diverge(ci.semantics),
              "may_diverge(Call) == true (external control transfer)");
    }

    // ---- Helpers for proof/rewrite facets --------------------------------
    {
        check(!a08::may_diverge(model.find("wadd")->semantics),
              "may_diverge(wadd) == false (no Call)");
        check(!a08::has_observable_effects(model.find("wadd")->semantics),
              "has_observable_effects(wadd) == false (Pure)");
        check(a08::has_observable_effects(model.find("wstore")->semantics),
              "has_observable_effects(wstore) == true (writes memory)");
        auto s = a08::summarize(model.find("wadd")->semantics);
        std::printf("INFO summarize(wadd): %s\n", s.to_string().c_str());
        check(s.pure_total && s.terminating && s.definedness && !s.observable,
              "summarize(wadd): pure_total/terminating/defined/non-observable");

        auto o1 = a08::interpret(model, "wadd", {{"a", V(3, 32)}, {"b", V(4, 32)}}, B);
        auto o2 = a08::interpret(model, "wadd", {{"a", V(3, 32)}, {"b", V(4, 32)}}, B);
        check(a08::equivalent_observables(o1, o2),
              "equivalent_observables: identical bounded runs match (EVIDENCE only)");
    }

    // ---- Missing operation is handled conservatively ---------------------
    {
        auto o = a08::interpret(model, "does_not_exist", {}, B);
        check(!o.terminated && !o.trapped && !o.result.defined,
              "missing operation -> terminated=false, undefined result (no approximation)");
    }

    std::printf("\n==== A08 RESULT: %d passed, %d failed ====\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
