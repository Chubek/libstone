// clang libFuzzer entry point for the frontend/compiler/reference VM path.
// Development-only; build with -DCCAMR_BUILD_FUZZERS=ON using clang. The
// budget is deliberately larger than the old 4 KiB smoke bound: it still
// bounds every allocation and recursion, but lets a fuzz iteration cover a
// realistic short program. CTest runs a bounded `-runs` smoke budget over the
// checked-in seed corpus in tests/conformance/fuzz_seeds.
#include <ccamr/ccamr.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    ccamr::Limits limits;
    limits.source_bytes = 16384;
    limits.tokens = 16384;
    limits.nesting = 64;
    limits.instructions = 16384;
    limits.stack = 1024;
    limits.locals = 512;
    try {
        (void)ccamr::run(std::string_view(reinterpret_cast<const char*>(data), size), limits);
    } catch (const ccamr::Error&) {
    } catch (const std::exception&) {
    }
    return 0;
}
