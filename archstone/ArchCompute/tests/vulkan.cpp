#include <archcompute/compute.hpp>
#include <cstdlib>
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
    throw std::runtime_error("Vulkan accepted an invalid operation");
}
}

int main() {
    const auto devices = vulkan_devices();
    const auto* api = ac_get_api(AC_ABI_VERSION);
    check(api->vulkan_available(), "Vulkan build support not advertised");
    auto engine = std::unique_ptr<ac_engine, decltype(&ac_engine_free)>(api->create(), ac_engine_free);
    std::size_t added{};
    check(api->discover_vulkan(engine.get(), &added) == 0 && added == devices.size(), "C ABI discovery failed");

    std::size_t physical = 0;
    std::mt19937 rng(1037);
    const auto scalar = scalar_cpu();
    for (const auto& device : devices) {
        const auto& resource = device.resource;
        if (resource.kind == AC_GPU && resource.access == AC_RUNTIME) {
            ++physical;
            check(resource.domain == "gpu." + resource.id.substr(7), "invalid Vulkan GPU domain");
        } else {
            check(resource.kind == AC_VIRTUAL && resource.access == AC_SIMULATED, "invalid Vulkan classification");
        }
        check(!supports(resource, AC_U32, AC_SUM) && !supports(resource, AC_F32, AC_ADD), "invalid Vulkan profile");
        rejects([&] { device.execute(AC_F32, AC_ADD, {}, {}, {}); });
        Words one{1};
        rejects([&] { device.execute(AC_U32, AC_SUM, one, {}, one); });
        rejects([&] { device.execute(AC_U32, AC_ADD, one, {}, one); });
        for (auto size : {1u, 63u, 64u, 65u, 65537u, 3u}) {
            if (size > resource.max_words) continue;
            Words a(size), b(size), expected(size), out(size);
            for (auto& value : a) value = rng();
            for (auto& value : b) value = rng();
            for (auto op : {AC_ADD, AC_SUB, AC_MUL, AC_AND, AC_OR, AC_XOR, AC_MIN, AC_MAX}) {
                scalar.execute(AC_U32, op, a, b, expected);
                device.execute(AC_U32, op, a, b, out);
                check(out == expected, "Vulkan vector result differs from the scalar oracle");
            }
            scalar.execute(AC_U32, AC_ADD, a, b, expected);
            device.execute(AC_U32, AC_ADD, a, b, a);
            check(a == expected, "Vulkan aliased output differs from the scalar oracle");
        }

        Engine executor;
        executor.add(device);
        auto program = parse_program("computeir 1\ninput a u32 401\ninput b u32 401\n"
                                     "let c mul a b\nlet d xor c a\noutput d\n");
        Options options;
        options.only_resource = resource.id;
        options.tile_words = 97;
        const auto plan = executor.plan(program, options);
        const auto result = executor.run(program, plan, {{"a", Words(401, 17)}, {"b", Words(401, 3)}}, options);
        check(result.outputs.at("d").words == Words(401, (17u * 3u) ^ 17u), "incorrect Vulkan engine result");
        std::cout << resource.label << " (" << resource.id << "): "
                  << (resource.access == AC_SIMULATED ? "simulated" : "physical") << ", u32 operations passed\n";
    }
    if (std::getenv("ARCHCOMPUTE_REQUIRE_VULKAN_GPU"))
        check(physical != 0, "required physical Vulkan GPU unavailable");
    return devices.empty() ? 77 : 0;
}
