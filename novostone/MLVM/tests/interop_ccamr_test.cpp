#include <MLVM/interop/ccamr.hpp>
#include <MLVM/interop/ccamr_dialect.hpp>
#include <MLVM/syntax/module.hpp>
#include <ccamr/vm.hpp>
#include <cassert>

int main() {
    ccamr::State state;
    assert(mlvm::interop::install_ccamr(state));
    assert(!mlvm::interop::install_ccamr(state));
    auto result = ccamr::state_execute(state, ccamr::compile("return mlvm_check_lua('return 42')", state.limits()));
    assert(result.as_boolean() && *result.as_boolean());
    bool failed = false;
    try {
        ccamr::state_execute(state, ccamr::compile("return mlvm_check_lua('local =')", state.limits()));
    } catch (const ccamr::Error&) { failed = true; }
    assert(failed);
    failed = false;
    try { mlvm::interop::check_lua(std::string("return 1\0x", 10)); }
    catch (const std::invalid_argument&) { failed = true; }
    assert(failed);

    mlvm::dialect::Registry registry;
    registry.add(mlvm::interop::load_ccamr_dialect(state, R"(
        local ns = "calc"
        local word = ns .. ".word"
        return {
            namespace = ns,
            operations = {
                {name = ns .. ".branch", operands = {word, word}, results = {word},
                 regions = 1, successors = 2, effects = {"read", "write"}},
                {name = ns .. ".nop", effects = {"pure"}},
            },
        }
    )"));
    const auto* op = registry.find("calc.branch");
    assert(op && op->effects.count == 2 && std::string_view(op->effects.items[0]) == "read");
    assert(registry.verify({"calc.branch", {"calc.word", "calc.word"}, {"calc.word"}, 1, 2}).empty());
    assert(!registry.verify({"calc.branch", {"calc.word", "calc.word"}, {"calc.word"}, 1, 1}).empty());
    assert(registry.verify({"calc.nop", {}, {}, 0, 0}).empty());
    const auto module = mlvm::syntax::parse("module { calc.nop(); }", *registry.native_handle());
    assert(module.operations.size() == 1 && module.operations[0].name == "calc.nop");

    auto reject = [&](std::string_view source, std::string_view path) {
        try {
            registry.add(mlvm::interop::load_ccamr_dialect(state, source));
        } catch (const std::invalid_argument& error) {
            assert(std::string_view(error.what()).find(path) != std::string_view::npos);
            return;
        }
        assert(false);
    };
    reject("return {namespace = 'bad', operations = {[2] = {}}}", "dialect.operations");
    reject("return {namespace = 'bad', operations = {{name = 'bad.x', effects = {'pure'}, "
           "regions = 1.5}}}", "dialect.operations[1].regions");
    reject("return {namespace = 'bad\\0hidden', operations = {}}", "dialect.namespace");
    reject("return setmetatable({operations = {}}, {__index = {namespace = 'bad'}})",
           "dialect.namespace");
    reject("return {namespace = 'bad', operations = {{name = 'bad.ok', effects = {'pure'}}, "
           "{name = 'bad.x', effects = {'pure', 'write'}}}}", "pure");
    assert(!registry.find_dialect("bad") && !registry.find("bad.ok"));
}
