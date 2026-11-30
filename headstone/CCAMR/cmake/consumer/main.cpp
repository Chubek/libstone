#include <ccamr/ccamr.hpp>
#include <cstdint>
#include <variant>
int main() {
    const auto value = ccamr::run("return 6 * 7");
    if (!std::holds_alternative<std::int64_t>(value.storage())) return 1;
    return std::get<std::int64_t>(value.storage()) == 42 ? 0 : 2;
}
