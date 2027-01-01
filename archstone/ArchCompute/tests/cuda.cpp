#include <archcompute/compute.hpp>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <future>
#include <iostream>
#include <random>
#include <stdexcept>

using namespace archcompute;

namespace {
void check(bool okay, const char* message) {
    if (!okay) throw std::runtime_error(message);
}

template<class Fn> void rejects(Fn fn) {
    try { fn(); }
    catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("CUDA accepted an invalid dispatch");
}

bool nan_word(Word value) {
    return (value & 0x7fffffffu) > 0x7f800000u;
}

void check_float(const Provider& gpu, const Provider& cpu) {
    // Include signed zero, subnormals, finite extremes, infinities and NaNs.
    constexpr Word values[]{0, 0x80000000u, 1, 0x807fffffu, 0x00800000u,
        0x3f800000u, 0xbf800000u, 0x3f000000u, 0x7f7fffffu, 0xff7fffffu,
        0x7f800000u, 0xff800000u, 0x7fc00001u};
    Words a, b;
    for (auto x : values) {
        for (auto y : values) {
            a.push_back(x);
            b.push_back(y);
        }
    }
    Words expected(a.size()), out(a.size());
    for (auto op : {AC_ADD, AC_SUB, AC_MUL}) {
        cpu.execute(AC_F32, op, a, b, expected);
        gpu.execute(AC_F32, op, a, b, out);
        for (std::size_t i = 0; i < a.size(); ++i)
            check(nan_word(expected[i]) ? nan_word(out[i]) : out[i] == expected[i], "CUDA f32 result differs");
    }
}

void check_dispatch(const Provider& gpu) {
    const auto& resource = gpu.resource;
    check(resource.kind == AC_GPU && resource.access == AC_RUNTIME &&
          resource.id.starts_with("cuda.") && resource.domain == "gpu." + resource.id.substr(5),
          "invalid CUDA classification");
    check(resource.op_mask == integer_ops && resource.type_mask == (AC_TYPE_BIT(AC_U32) | AC_TYPE_BIT(AC_F32)),
          "invalid CUDA profile");
    Words one{1};
    rejects([&] { gpu.execute(AC_F32, AC_SUM, one, {}, one); });
    rejects([&] { gpu.execute(AC_F32, AC_XOR, one, one, one); });
    rejects([&] { gpu.execute(AC_U32, AC_ADD, one, {}, one); });
    rejects([&] { gpu.execute(AC_U32, AC_SUM, one, one, one); });
    rejects([&] { gpu.execute(AC_U32, AC_ADD, {}, {}, {}); });
    const auto scalar = scalar_cpu();
    std::mt19937 rng(1037);
    for (auto size : {1u, 127u, 128u, 129u, 255u, 256u, 257u, 65537u, 3u}) {
        check(size <= resource.max_words, "CUDA device too small for hardware test");
        Words a(size), b(size), expected(size), out(size);
        for (auto& value : a) value = rng();
        for (auto& value : b) value = rng();
        for (auto op : {AC_ADD, AC_SUB, AC_MUL, AC_AND, AC_OR, AC_XOR, AC_MIN, AC_MAX}) {
            scalar.execute(AC_U32, op, a, b, expected);
            gpu.execute(AC_U32, op, a, b, out);
            check(out == expected, "CUDA u32 vector result differs");
        }
        std::array<Word, 1> total{}, actual{};
        scalar.execute(AC_U32, AC_SUM, a, {}, total);
        gpu.execute(AC_U32, AC_SUM, a, {}, actual);
        check(actual == total, "CUDA u32 reduction result differs");
        scalar.execute(AC_U32, AC_ADD, a, b, expected);
        gpu.execute(AC_U32, AC_ADD, a, b, a);
        check(a == expected, "CUDA aliased output differs");
    }
    check_float(gpu, scalar);
}

void check_engine(const Provider& gpu) {
    Engine engine;
    engine.add(gpu);
    const auto program = parse_program("computeir 1\ninput a u32 401\ninput b u32 401\n"
                                       "let c mul a b\nlet d xor c a\nlet s sum d\noutput d\noutput s\n");
    Options options;
    options.only_resource = gpu.resource.id;
    options.tile_words = 97;
    const auto plan = engine.plan(program, options);
    const auto result = engine.run(program, plan, {{"a", Words(401, 17)}, {"b", Words(401, 3)}}, options);
    const Word expected = (17u * 3u) ^ 17u;
    check(result.outputs.at("d").words == Words(401, expected), "CUDA tiled pipeline result differs");
    check(result.outputs.at("s").words == Words{401 * expected}, "CUDA tiled reduction result differs");

    // Calls through separate threads share and serialize the same CUDA state.
    const auto dispatch = [&gpu](Word input) {
        Words a(1025, input), b(1025, 2), out(1025);
        gpu.execute(AC_U32, AC_MUL, a, b, out);
        check(out == Words(1025, input * 2), "CUDA dispatch from another thread differs");
    };
    auto other = std::async(std::launch::async, dispatch, 3);
    dispatch(5);
    other.get();
}
}

int main() try {
    const auto* api = ac_get_api(AC_ABI_VERSION);
    check(api->cuda_available() && ac_cuda_available() && cuda_available(), "CUDA build support not advertised");
    const auto engine = std::unique_ptr<ac_engine, decltype(api->destroy)>(api->create(), api->destroy);
    check(bool(engine), "C ABI engine creation failed");
    std::size_t added{};
    const bool required = std::getenv("ARCHCOMPUTE_REQUIRE_CUDA") != nullptr;
    if (api->discover_cuda(engine.get(), &added) != 0) {
        const std::string error = api->error();
        if (required || !error.starts_with("cannot load CUDA driver:")) throw std::runtime_error(error);
        std::cout << error << '\n';
        return 77;
    }
    const auto devices = cuda_devices();
    check(added == devices.size() && added == api->resource_count(engine.get()), "C ABI CUDA discovery differs");
    if (devices.empty()) {
        check(!required, "required physical CUDA GPU unavailable");
        std::cout << "No visible CUDA devices\n";
        return 77;
    }

    for (const auto& device : devices) {
        check_dispatch(device);
        check_engine(device);
        std::cout << device.resource.label << " (" << device.resource.id
                  << "): u32 vector and sum, f32 vector, tiled execution passed\n";
    }
    check(api->discover_cuda(engine.get(), &added) != 0 && added == 0 &&
          api->resource_count(engine.get()) == devices.size(), "CUDA duplicate registration was not rejected atomically");
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
