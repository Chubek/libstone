// Test-only, explicitly typed CCAMR host adapter. It is not a generic IDL loader.
#include <ccamr/ccamr.hpp>
#include <climits>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>

extern "C" int add(int, int);
static_assert(CHAR_BIT == 8 && sizeof(int) * CHAR_BIT == 32,
              "fixture requires an 8-bit byte and 32-bit C int");

static ccamr::Value kernel_add(ccamr::State&, std::span<const ccamr::Value> args,
                               ccamr::Span where) {
    if (args.size() != 2 || !args[0].as_integer() || !args[1].as_integer())
        throw ccamr::Error(where, "kernel_add requires two integers");
    const auto a = *args[0].as_integer(), b = *args[1].as_integer();
    // Restrict both operands and the sum before converting or calling C.
    constexpr auto lo = std::numeric_limits<int>::min();
    constexpr auto hi = std::numeric_limits<int>::max();
    if (a < lo || a > hi || b < lo || b > hi || a + b < lo || a + b > hi)
        throw ccamr::Error(where, "kernel_add integer out of range");
    return ccamr::Value(static_cast<std::int64_t>(add(static_cast<int>(a), static_cast<int>(b))));
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        ccamr::State state;
        ccamr::stdlib::meta::register_library(state);
        ccamr::stdlib::install_host_policy(state, ccamr::stdlib::HostPolicy::development(argv[1]));
        if (!state.register_function("kernel_add", &kernel_add) ||
            !state.register_value("__ccamr.meta.path", ccamr::Value(std::string(argv[1]))))
            return 2;
        const auto result = ccamr::run(state, R"(
local m = meta.load_library('millstone_arithmetic')
local out = ''
for a = -10, 10 do
  for b = -10, 10 do
    out = out .. tostring(m.add(a,b)) .. '\n'
  end
end
assert(not pcall(m.add, 'bad', 1))
assert(not pcall(m.add, 2147483647, 1))
return out
)");
        const auto* text = result.as_string();
        if (!text) return 2;
        std::cout << *text;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
