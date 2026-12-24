#include "sequentir/ccamr.hpp"
#include <fstream>
#include <iostream>
#include <sstream>

int main() {
    std::ifstream file("scripts/sequentir.lua");
    if (!file) return 1;
    std::ostringstream module;
    module << file.rdbuf();
    ccamr::State state;
    if (!sequentir::ccamr_bridge::install(state)) return 1;
    std::string script = "local function load_seq()\n" + module.str() + R"(
end
local seq = load_seq()
local ir = [[sequent 1
func f u32
join entry
cut add 20 22 -> x:u32
return x
end
]]
seq.verify(ir)
seq.analyze(ir)
local result = seq.transform(ir, function(s, api) return api.fold(s) end)
return seq_native("std.eval.run", "f\n" .. result)
)";
    auto result = ccamr::eval(state, script);
    if (!result.ok()) { std::cerr << result.message << '\n'; return 1; }
    if (!result.value.as_string() || *result.value.as_string() != "42") return 1;
    auto invalid = ccamr::eval(state, "return seq_native('std.verify.check', 'invalid')");
    if (invalid.ok()) return 1;
    auto invalid_transform = ccamr::eval(state,
        "local function load_seq()\n" + module.str() + R"(
end
local seq = load_seq()
return seq.transform("invalid", function(s, api) return s end)
)");
    if (invalid_transform.ok()) return 1;
    auto invalid_result = ccamr::eval(state,
        "local function load_seq()\n" + module.str() + R"(
end
local seq = load_seq()
local ir = [[sequent 1
func f u32
join entry
cut add 20 22 -> x:u32
return x
end
]]
seq.verify(ir)
return seq.transform(ir, function(s, api) return "invalid" end)
)");
    if (invalid_result.ok()) return 1;
    return 0;
}
