#include <MLVM/interop/xtl.hpp>
#include <MLVM/interop/xtl_dialect.hpp>
#include <MLVM/syntax/module.hpp>
#include <cassert>

int main() {
    Tcl_Interp *ip = Tcl_CreateInterp();
    assert(ip && mlvm::interop::install_xtl(ip));
    assert(!mlvm::interop::install_xtl(ip));
    assert(Tcl_Eval(ip, "mlvm_check_lua {return 42}") == TCL_OK);
    assert(Tcl_Eval(ip, "mlvm_check_lua {local =}") == TCL_ERROR);
    assert(Tcl_Eval(ip, "mlvm_check_lua") == TCL_ERROR);

    mlvm::dialect::Registry registry;
    registry.add(mlvm::interop::load_xtl_dialect(ip, R"(
        set ns calc
        set word ${ns}.word
        set branch [dict create name ${ns}.branch operands [list $word $word] \
                    results [list $word] regions 1 successors 2 effects {read write}]
        set nop [dict create name ${ns}.nop effects {pure}]
        return [dict create namespace $ns operations [list $branch $nop]]
    )"));
    auto reject = [&](std::string_view source, std::string_view path) {
        try {
            registry.add(mlvm::interop::load_xtl_dialect(ip, source));
        } catch (const std::invalid_argument& error) {
            assert(std::string_view(error.what()).find(path) != std::string_view::npos);
            return;
        }
        assert(false);
    };
    reject("dict create namespace bad typo {}", "dialect.typo");
    reject("dict create namespace bad operations \"\\{\"", "dialect.operations");
    reject("dict create namespace bad operations {{name bad.x effects pure successors -1}}",
           "dialect.operations[1].successors");
    reject("dict create namespace bad\\x00hidden operations {}", "dialect.namespace");
    reject("dict create namespace bad operations {{name bad.ok effects pure} "
           "{name bad.x effects {pure write}}}", "pure");
    assert(!registry.find_dialect("bad") && !registry.find("bad.ok"));

    bool failed = false;
    try { mlvm::interop::load_xtl_dialect(ip, "error {descriptor script failed}"); }
    catch (const std::runtime_error& error) {
        failed = std::string_view(error.what()).find("descriptor script failed") != std::string_view::npos;
    }
    assert(failed);
    Tcl_DeleteInterp(ip);

    const auto* op = registry.find("calc.branch");
    assert(op && op->effects.count == 2 && std::string_view(op->effects.items[1]) == "write");
    assert(registry.verify({"calc.branch", {"calc.word", "calc.word"}, {"calc.word"}, 1, 2}).empty());
    assert(!registry.verify({"calc.branch", {"calc.word", "calc.word"}, {"calc.word"}, 0, 2}).empty());
    assert(registry.verify({"calc.nop", {}, {}, 0, 0}).empty());
    const auto module = mlvm::syntax::parse("module { calc.nop(); }", *registry.native_handle());
    assert(module.operations.size() == 1 && module.operations[0].name == "calc.nop");
}
