#include <ccamr/ccamr.hpp>
#include <cstdint>
#include <variant>

// Second translation unit for the ODR / multi-TU link check. Keep this limited
// to the documented top-level API so it stays valid as internals evolve.
int other_translation_unit() {
    auto result = ccamr::run("return 5");
    if (!std::holds_alternative<std::int64_t>(result.storage())) return 1;
    return std::get<std::int64_t>(result.storage()) == 5 ? 0 : 2;
}
