// Second translation unit for the umbrella integration test.
//
// Includes the umbrella header again (a different TU) and calls inline
// definitions that both units instantiate, so the link step proves ODR safety
// of `ccamr/ccamr.hpp` and the headers it pulls in.
#include <ccamr/ccamr.hpp>

#include <cstdint>
#include <string>
#include <variant>

int integration_second_tu() {
    ccamr::Limits limits;
    const ccamr::Value value = ccamr::run("return 6 * 7", limits);
    const auto* integer = std::get_if<std::int64_t>(&value.storage());
    if (integer == nullptr || *integer != 42) return 1;

    std::string text;
    if (!ccamr::value_tostring(value, text) || text != "42") return 2;

    const ccamr::BackendStatus status =
        ccamr::backend_status({ccamr::Backend::native, ccamr::Architecture::amd64, ""});
    if (status.available) return 3;

    // Exercise a second inline-only helper shared with the first TU.
    const ccamr::Value sum(ccamr::wrap_add(20, 22));
    if (!ccamr::raw_equal(sum, ccamr::Value(42))) return 4;
    return 0;
}
