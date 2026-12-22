#include "MLVM/optimization/pass_manager.h"

#include <cassert>
#include <stdexcept>

int main()
{
    int ir = 2, base_runs = 0, dependent_runs = 0;
    mlvm::optimization::PassManager<int> pm(ir);
    auto base = [&](int &value, auto &) { ++base_runs; return value; };
    auto dependent = [&](int &, auto &manager) {
        ++dependent_runs;
        return manager.template analysis<int>("base", {}, base) * 2;
    };
    assert(pm.analysis<int>("dependent", {"base"}, dependent) == 4);
    assert(pm.analysis<int>("dependent", {"base"}, dependent) == 4);
    assert(base_runs == 1 && dependent_runs == 1);
    pm.invalidate({"dependent"});
    assert(pm.analysis<int>("dependent", {"base"}, dependent) == 4);
    assert(base_runs == 2 && dependent_runs == 2);
    pm.add([](int &value, auto &) {
        value = 5;
        return mlvm::optimization::PassManager<int>::Names{};
    });
    pm.run();
    assert(pm.analysis<int>("dependent", {"base"}, dependent) == 10);
    assert(base_runs == 3 && dependent_runs == 3);

    mlvm::optimization::PassManager<int> failure(ir);
    failure.analysis<int>("base", {}, base);
    failure.add([](int &value, auto &) -> mlvm::optimization::PassManager<int>::Names {
        value = 9;
        throw std::runtime_error("partial mutation");
    });
    try { failure.run(); assert(false); } catch (const std::runtime_error &) {}
    assert(failure.analysis<int>("base", {}, base) == 9);

    bool cycle = false;
    try {
        pm.analysis<int>("cycle", {}, [](int &, auto &manager) {
            return manager.template analysis<int>("cycle", {}, [](int &, auto &) { return 0; });
        });
    } catch (const std::logic_error &) { cycle = true; }
    assert(cycle);
}
