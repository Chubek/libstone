/** @file tests/test_lua.cpp
 *  @brief Macro lifecycle, native IR emission and graph snapshots.
 */
#include "Jiterati-Macro.hpp"

#include <cstdio>
#include "PassInterpreter.hpp"

int main() {
    {
        sol::state lua;
        lua.open_libraries(sol::lib::base, sol::lib::package);
        lua_getglobal(lua.lua_state(), "package");
        lua_getfield(lua.lua_state(), -1, "preload");
        lua_pushcfunction(lua.lua_state(), luaopen_ljiterati);
        lua_setfield(lua.lua_state(), -2, "ljiterati");
        lua_pop(lua.lua_state(), 2);
        lua.script(R"lua(
            local j = require("ljiterati")
            assert(j == ljiterati and j == require("ljiterati"))
            assert(type(j.vm.synthesize) == "function" and Machine == nil)
            assert(j.macro.count() == 0)
            local m = j.macro.new("NativeModuleMacro")
            m.main = function(value) return value end
            assert(j.macro.run("NativeModuleMacro", 47) == 47)
        )lua");
    }

    jiterati::LuaRuntime runtime;
    runtime.open_libraries();
    runtime.bind_api();
    runtime.run_string(R"lua(
        assert(require("ljiterati") == ljiterati and ljiterati.macro.count() == 0)
        M = ljiterati.macro.new "QuickAdd"
        ran = false
        M.init = function() init_seen = true end
        M.main = function()
            assert(ljiterati.insn.load(1) == "load")
            ljiterati.insn.load(2)
            ljiterati.insn.add()
            ljiterati.insn.ret()
            ran = true
        end
        M.cleanup = function() cleanup_seen = true end
        ljiterati.macro.run(M)
    )lua");

    CHECK(runtime.registry().has("QuickAdd"));
    CHECK(runtime.registry().size() == 1);
    CHECK(runtime.state()["ran"].get<bool>());
    CHECK(runtime.state()["init_seen"].get<bool>());
    CHECK(runtime.state()["cleanup_seen"].get<bool>());
    CHECK(runtime.state()["ljiterati"]["runtime"]["arch"].get<sol::function>()().valid());

    runtime.run_string(R"lua(
        local api = ljiterati.macro
        local M = api.new("Lifecycle")
        local log = {}
        M.init = function() log[#log + 1] = "init" end
        M.main = function(a, b)
            log[#log + 1] = "main"
            return b, nil, a
        end
        M.cleanup = function() log[#log + 1] = "cleanup" end
        local b, hole, a = M:run(3, 5)
        assert(b == 5 and hole == nil and a == 3)
        assert(table.concat(log, ",") == "init,main,cleanup")
        assert(api.get("Lifecycle") == M and api.run("Lifecycle", 7, 11) == 11)
        local replacement = api.new("Lifecycle")
        assert(api.get("Lifecycle") == replacement and api.count() == 2)

        log = {}
        M.main = function() error("main failed") end
        local ok, err = pcall(M.run)
        assert(not ok and err:find("main failed", 1, true))
        assert(table.concat(log, ",") == "init,cleanup")

        local ir, insn = ljiterati.ir, ljiterati.insn
        local add = dofile("Macros/QuickAdd.lua")
        sum = ir.build("sum", "i32", { "i32", "i32" }, add.run)
        countdown = ir.build("countdown", "void", { "i32" }, dofile("Macros/CountDownLoop.lua").run)
        assert(ir.print(countdown):find("condbr", 1, true))
        local cfg = dofile("Macros/ControlFlowGraph.lua").run(countdown)
        local dfg = dofile("Macros/DataFlowGraph.lua").run(sum)
        assert(cfg.kind == "cfg" and cfg.nodes[cfg.entry].name == "entry")
        assert(#cfg.nodes == 4 and #cfg.edges == 4)
        local backedge = false
        for _, edge in ipairs(cfg.edges) do
            if cfg.nodes[edge.from].name:find("fallthrough", 1, true)
                    and cfg.nodes[edge.to].name == "countdown.loop" then
                backedge = true
            end
        end
        assert(backedge and dfg.kind == "dfg")
        assert(#dfg.nodes == 4 and #dfg.edges == 3)
        assert(dfg.nodes[dfg.edges[1].from].kind == "parameter")
        assert(dfg.nodes[dfg.edges[1].to].opcode == "add")
        assert(dfg.nodes[dfg.edges[3].from].opcode == "add")
        assert(dfg.nodes[dfg.edges[3].to].opcode == "ret")

        local pdg = dofile("Macros/ProgramDependenceGraph.lua").run(countdown)
        local initialized, loop_carried = false, false
        for _, edge in ipairs(pdg.edges) do
            if edge.kind == "memory" and edge.flow then
                local from, to = pdg.nodes[edge.from], pdg.nodes[edge.to]
                assert(from.opcode == "store" and to.opcode == "load")
                if from.block_name == "entry" then initialized = true
                else loop_carried = true end
            end
        end
        assert(initialized and loop_carried)
        assert(not pcall(ljiterati.graph.cfg, {}))

        local ok, err = pcall(ir.build, "broken", "void", {}, function()
            insn.jump("missing")
        end)
        assert(not ok and err:find("undefined macro label: missing", 1, true))
        assert(insn.ret_void() == "ret_void")

        local nested
        outer = ir.build("outer", "i32", {"i32"}, function(arg)
            local ok, err = pcall(ir.build, "wrong", "i32", {}, function()
                insn.load(arg)
            end)
            assert(not ok and err:find("another function build", 1, true))
            nested = ir.build("nested", "i32", {}, function()
                insn.const_i32(2)
                insn.ret()
            end)
            insn.load(arg)
            insn.ret()
        end)
        assert(ljiterati.graph.dfg(nested).nodes[1].value == "2")
    )lua");

    auto* sum = runtime.state()["sum"].get<jiterati::Function*>();
    auto* countdown = runtime.state()["countdown"].get<jiterati::Function*>();
    auto* outer = runtime.state()["outer"].get<jiterati::Function*>();
    auto addition = pass_test::execute(*sum, {19, 23});
    CHECK(!addition.trapped && addition.returned == 42);
    CHECK(!pass_test::execute(*countdown, {0}).trapped);
    CHECK(!pass_test::execute(*countdown, {5}).trapped);
    auto identity = pass_test::execute(*outer, {37});
    CHECK(!identity.trapped && identity.returned == 37);

    {
        using jiterati::Type;
        jiterati::Module module("diamond");
        auto* fn = module.create_function("diamond", Type::i32(), {Type::i1(), Type::i32()});
        auto* entry = fn->create_block("entry");
        auto* left = fn->create_block("left");
        auto* right = fn->create_block("right");
        auto* join = fn->create_block("join");
        auto* dead = fn->create_block("dead");
        auto one = fn->const_i32(1);
        entry->cond_br(entry->arg(0), left, right);
        auto lhs = left->add(entry->arg(1), one);
        left->br(join);
        auto rhs = right->sub(entry->arg(1), one);
        right->br(join);
        join->ret(join->phi(Type::i32(), {{left, lhs}, {right, rhs}}));
        dead->ret(one);
        runtime.state()["diamond"] = fn;
        runtime.run_string(R"lua(
            local cfg = ljiterati.graph.cfg(diamond)
            assert(#cfg.nodes == 5 and #cfg.edges == 4)
            assert(cfg.nodes[cfg.edges[1].to].name == "left" and cfg.edges[1].successor == 1)
            assert(cfg.nodes[cfg.edges[2].to].name == "right" and cfg.edges[2].successor == 2)
            assert(cfg.nodes[5].name == "dead")
            pdg = dofile("Macros/ProgramDependenceGraph.lua").run(diamond)
            assert(pdg.kind == "pdg")
            local left_phi, right_phi, control, constants = false, false, 0, 0
            for _, edge in ipairs(pdg.edges) do
                local from, to = pdg.nodes[edge.from], pdg.nodes[edge.to]
                if edge.kind == "control" then
                    assert(from.opcode == "condbr")
                    assert(to.block_name == (edge.successor == 1 and "left" or "right"))
                    control = control + 1
                elseif from.kind == "constant" then
                    assert(from.value == "1")
                    constants = constants + 1
                elseif to.opcode == "phi" then
                    if from.opcode == "add" then
                        left_phi = edge.operand == 2 and edge.incoming_block == 2
                    elseif from.opcode == "sub" then
                        right_phi = edge.operand == 4 and edge.incoming_block == 3
                    end
                end
            end
            assert(control == 4 and constants == 3 and left_phi and right_phi)
            diamond = nil
        )lua");
    }
    runtime.run_string(R"lua(
        assert(pdg.name == "diamond" and pdg.nodes[pdg.edges[1].to].opcode == "condbr")
    )lua");

    std::printf("test_lua passed\n");
    return 0;
}
