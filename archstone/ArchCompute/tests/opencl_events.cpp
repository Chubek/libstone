#include <archcompute/compute.hpp>
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <numeric>
#include <random>
#include <stdexcept>

using namespace archcompute;

namespace {
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

template<class F> void rejects(F call) {
    try {
        call();
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error("invalid OpenCL reduction was accepted");
}
}

int main() {
    auto devices = opencl_devices();
    if (devices.empty()) {
        check(!std::getenv("ARCHCOMPUTE_REQUIRE_OPENCL"), "required OpenCL device unavailable");
        std::cout << "No OpenCL devices available\n";
        return 77;
    }
    std::mt19937 rng(17023);
    for (const auto& device : devices) {
        const auto& resource = device.resource;
        check(supports(resource, AC_U32, AC_SUM), "missing OpenCL u32 sum");
        check(!supports(resource, AC_F32, AC_SUM), "unexpected OpenCL f32 sum");
        // Include tails, power-of-two boundaries, several dependent passes, and
        // a smaller dispatch on the same buffers after the largest one.
        for (auto count : {1u, 2u, 255u, 256u, 257u, 65537u, 17u}) {
            if (count > resource.max_words) continue;
            Words input(count);
            for (auto& word : input) word = rng();
            input[0] = std::numeric_limits<Word>::max() - 1;
            if (count > 1) input[1] = 2;
            Words ones(count, 1);
            device.execute(AC_U32, AC_ADD, input, ones, input);
            const auto expected = std::accumulate(input.begin(), input.end(), Word{0});
            Words output(1);
            device.execute(AC_U32, AC_SUM, input, {}, output);
            check(output[0] == expected, "OpenCL reduction differs from modulo-u32 sum");
            device.execute(AC_U32, AC_SUM, input, {}, std::span<Word>(input).last(1));
            check(input.back() == expected, "OpenCL reduction failed with aliased output");
        }

        Words one(1, 1), two(2, 2);
        rejects([&] { device.execute(AC_U32, AC_SUM, {}, {}, one); });
        rejects([&] { device.execute(AC_U32, AC_SUM, one, one, one); });
        rejects([&] { device.execute(AC_U32, AC_SUM, one, {}, two); });
        rejects([&] { device.execute(AC_F32, AC_SUM, one, {}, one); });

        Engine engine;
        engine.add(device);
        auto program = parse_program("computeir 1\ninput a u32 401\nlet s sum a\noutput s\n");
        Options options;
        options.only_resource = resource.id;
        options.tile_words = static_cast<std::size_t>(std::min<std::uint64_t>(resource.max_words, 131));
        Bindings inputs{{"a", Words(401, std::numeric_limits<Word>::max())}};
        auto plan = engine.plan(program, options);
        check(plan.tiles.size() > 1, "OpenCL sum did not produce multiple tiles");
        auto result = engine.run(program, plan, inputs, options);
        check(result.outputs.at("s").words == Words{Word{0} - 401u}, "tiled OpenCL sum differs from reference");
        std::cout << resource.label << ": OpenCL reduction and completion checks passed\n";
    }
}
