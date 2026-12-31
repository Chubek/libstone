#include <MLVM/interop/extens1bl.hpp>
#include <MLVM/syntax/module.hpp>

#include <cassert>

namespace {

void check_script(ex1_language language, std::string_view source, std::string_view invalid)
{
    if (!ex1_available(language))
        return;
    mlvm::dialect::Registry registry;
    registry.add(mlvm::interop::load_script_dialect(language, source));
    const auto parsed = mlvm::syntax::parse("module { %a = demo.seed(); }", *registry.native_handle());
    assert(parsed.operations.size() == 1);
    assert(parsed.operations[0].result_types == std::vector<std::string>{"i64"});
    try {
        mlvm::interop::load_script_dialect(language, invalid);
    } catch (const extens1bl::Error& error) {
        assert(error.status == EX1_SCRIPT);
        return;
    }
    assert(false && "invalid dialect script was accepted");
}

} // namespace

int main()
{
    check_script(EX1_CCAMR, R"(
        extens1bl("mlvm.dialect_name", "demo")
        extens1bl("mlvm.dialect_operation", "demo.seed", {}, {"i64"}, 0, 0, {"pure"})
    )", R"(extens1bl("mlvm.dialect_operation", "demo.seed", {}, {}, -1, 0, {"pure"}))");
    check_script(EX1_LAZULI, R"(
        extens1bl("mlvm.dialect_name", "demo")
        extens1bl("mlvm.dialect_operation", "demo.seed", [], ["i64"], 0, 0, ["pure"])
    )", R"(extens1bl("mlvm.dialect_name", 42))");
    check_script(EX1_XTL, R"(
        extens1bl mlvm.dialect_name demo
        extens1bl mlvm.dialect_operation demo.seed {} {i64} 0 0 {pure}
    )", "extens1bl mlvm.dialect_operation demo.seed {} {} -1 0 {pure}");
}
