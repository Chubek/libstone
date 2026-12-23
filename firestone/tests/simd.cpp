#include "libcompute/SIMD.hpp"
#include <array>

int main() {
    using firestone::compute::SIMD;
    std::array<float, SIMD::width> left{}, right{}, result{};
    for (std::size_t i = 0; i < SIMD::width; ++i) {
        left[i] = static_cast<float>(i + 1);
        right[i] = 2.0f;
    }
    const auto a = SIMD::batch::load_unaligned(left.data());
    const auto b = SIMD::batch::load_unaligned(right.data());
    (a * b + b).to_array(result.data());
    for (std::size_t i = 0; i < SIMD::width; ++i)
        if (result[i] != left[i] * 2.0f + 2.0f) return 1;
    // Test the fallback directly even on SSE hosts.
    using Scalar = simdette::batch<float, simdette::scalar>;
    float output = 0;
    (Scalar(3.0f) + Scalar(4.0f)).store_unaligned(&output);
    return output == 7.0f ? 0 : 1;
}
