#include <archcompute/compute.hpp>
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

using namespace archcompute;

int main() {
    constexpr std::uint32_t seed = 0x9a82b341u;
    std::mt19937 rng(seed);
    Engine engine;
    engine.add(scalar_cpu());
    engine.add(simd_cpu());
    engine.add(parallel_cpu(3));
    std::size_t comparisons = 0;
    for (unsigned trial = 0; trial < 120; ++trial) {
        const std::size_t lengths[] = {1, 3, 7, 17, 33, 129};
        const auto count = lengths[trial % 6];
        std::string source = "computeir 1\n";
        Bindings bindings;
        std::vector<Words> expected;
        for (unsigned i = 0; i < 3; ++i) {
            auto name = "v" + std::to_string(i);
            source += "input " + name + " u32 " + std::to_string(count) + "\n";
            Words words(count);
            for (auto& word : words) word = rng();
            bindings.emplace(name, words);
            expected.push_back(std::move(words));
        }
        const char* ops[] = {"add", "sub", "mul", "and", "or", "xor", "min", "max"};
        for (unsigned i = 3; i < 23; ++i) {
            const auto left = rng() % i, right = rng() % i, op = rng() % 8;
            source += "let v" + std::to_string(i) + " " + ops[op] + " v" +
                std::to_string(left) + " v" + std::to_string(right) + "\n";
            Words value(count);
            for (std::size_t k = 0; k < count; ++k) {
                Word a = expected[left][k], b = expected[right][k];
                switch (op) {
                case 0: value[k] = a + b; break;
                case 1: value[k] = a - b; break;
                case 2: value[k] = a * b; break;
                case 3: value[k] = a & b; break;
                case 4: value[k] = a | b; break;
                case 5: value[k] = a ^ b; break;
                case 6: value[k] = std::min(a, b); break;
                default: value[k] = std::max(a, b); break;
                }
            }
            expected.push_back(std::move(value));
        }
        // Check shared intermediate results and reductions, not only the last node.
        for (unsigned i = 3; i < 23; ++i)
            source += "output v" + std::to_string(i) + "\n";
        source += "let total sum v22\noutput total\n";
        Word sum = 0;
        for (Word x : expected.back()) sum += x;
        const auto program = parse_program(source);
        for (const char* provider : {"cpu.scalar", "cpu.simd", "cpu.parallel.3"}) {
            Options options;
            options.only_resource = provider;
            options.tile_words = 1 + (trial % 19);
            options.use_profiles = false;
            const auto result = engine.run(program, engine.plan(program, options), bindings, options);
            for (unsigned i = 3; i < 23; ++i) {
                if (result.outputs.at("v" + std::to_string(i)).words != expected[i])
                    throw std::runtime_error("DAG mismatch: seed=" + std::to_string(seed) +
                        " trial=" + std::to_string(trial) + " provider=" + provider +
                        " node=" + std::to_string(i));
                comparisons += count;
            }
            if (result.outputs.at("total").words != Words{sum})
                throw std::runtime_error("reduction mismatch: seed=" + std::to_string(seed) +
                    " trial=" + std::to_string(trial) + " provider=" + provider);
            ++comparisons;
        }
    }
    std::cout << "seed " << seed << "; " << comparisons
              << " independent u32 oracle comparisons across scalar, SIMD and parallel CPU\n";
}
