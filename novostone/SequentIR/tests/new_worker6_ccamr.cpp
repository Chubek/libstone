#include "sequentir/ccamr.hpp"
#include <iostream>

int main() {
    using namespace sequentir::ccamr_bridge;
    output_buffer output;
    if (collect(&output, "abc", 3) || collect(&output, nullptr, 0) ||
        output.text != "abc") return 1;
    if (!collect(&output, nullptr, 1) || !output.failed ||
        !collect(&output, "d", 1) || output.text != "abc") return 1;

    ccamr::State state;
    if (!install(state) || install(state)) return 1;
    auto result = ccamr::eval(state, R"(
local ir = [[sequent 1
func f u32
join entry
cut add 20 22 -> x:u32
return x
end
]]
local folded = seq_native("std.rewrite.fold", ir)
return seq_native("std.eval.run", "f\n" .. folded)
)");
    if (!result.ok()) { std::cerr << result.message << '\n'; return 1; }
    if (!result.value.as_string() || *result.value.as_string() != "42") return 1;
    if (ccamr::eval(state, "return seq_native('std.verify.check', 'invalid')").ok()) return 1;
    if (ccamr::eval(state, "return seq_native('std.version.get')").ok()) return 1;
    return 0;
}
