#include <MLVM/interop/mull.hpp>
#include <cassert>

int main() {
    mull::Runtime vm({});
    mlvm::interop::install_mull(vm);
    assert(vm.run("return MLVM:CheckLua(\"return 42\");").truth());
    bool failed = false;
    try { vm.run("return MLVM:CheckLua(\"local =\");"); }
    catch (const mull::Error&) { failed = true; }
    assert(failed);
    failed = false;
    try { vm.run("return MLVM:CheckLua(1);"); }
    catch (const mull::Error&) { failed = true; }
    assert(failed);
}
