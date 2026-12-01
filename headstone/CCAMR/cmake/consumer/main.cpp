#include <ccamr/ccamr.hpp>
#include <cstdint>
#include <variant>
int main() {
    constexpr auto source = "return math.floor(6.5) * string.len('1234567')";
    const auto value = ccamr::run(source);
    if (value.storage() != ccamr::Value(std::int64_t(42)).storage()) return 1;
    const auto tape_value = ccamr::vmweave::run_tape(ccamr::compile(source));
    return tape_value.storage() == value.storage() ? 0 : 2;
}
