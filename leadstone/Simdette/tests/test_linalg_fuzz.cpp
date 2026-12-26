#include "simdette/math/linalg.hpp"

#include <random>
#include <string_view>
#include <vector>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>

namespace {

constexpr float kTol = 2.0e-3F;

[[nodiscard]] bool finite(float value) {
    return std::isfinite(value);
}

[[nodiscard]] bool approx(float a, float b, float tol = kTol) {
    const float diff = simdette::abs(a - b);
    const float scale = simdette::max(1.0F, simdette::max(simdette::abs(a), simdette::abs(b)));
    return diff <= tol * scale;
}

[[nodiscard]] float sample(const uint8_t* data, std::size_t size, std::size_t offset) {
    if (size == 0) {
        return 0.0F;
    }

    const std::size_t i0 = offset % size;
    const std::size_t i1 = (offset + 1) % size;
    const uint16_t packed = (static_cast<uint16_t>(data[i0]) << 8) | static_cast<uint16_t>(data[i1]);
    const float n = static_cast<float>(packed) / 65535.0F;
    return n * 20.0F - 10.0F;
}

[[nodiscard]] simdette::fvec3 load_vec3(const uint8_t* data, std::size_t size, std::size_t base) {
    return simdette::fvec3{sample(data, size, base), sample(data, size, base + 2), sample(data, size, base + 4)};
}

[[nodiscard]] simdette::fmat3 load_mat3(const uint8_t* data, std::size_t size, std::size_t base) {
    return simdette::fmat3{
        sample(data, size, base + 0),  sample(data, size, base + 2),  sample(data, size, base + 4),
        sample(data, size, base + 6),  sample(data, size, base + 8),  sample(data, size, base + 10),
        sample(data, size, base + 12), sample(data, size, base + 14), sample(data, size, base + 16),
    };
}

[[nodiscard]] bool fuzz_target( const uint8_t* data, std::size_t size) {
    const simdette::fvec3 v = load_vec3(data, size, 0);
    const simdette::fvec3 w = load_vec3(data, size, 9);

    const float l2 = simdette::length_squared(v);
    const float dd = simdette::dot(v, v);

    if (l2 < -1.0e-4F || !approx(l2, dd, 1.0e-3F)) {
        return false;
    }

    const simdette::fvec3 vn = simdette::normalize(v);
    if (simdette::length(v) > 1.0e-4F) {
        if (!approx(simdette::length(vn), 1.0F, 2.0e-3F)) {
            return false;
        }
    }

    const simdette::fmat3 m = load_mat3(data, size, 21);
    const simdette::fmat3 tt = simdette::transpose(simdette::transpose(m));
    for (std::size_t r = 0; r < 3; ++r) {
        for (std::size_t c = 0; c < 3; ++c) {
            if (!approx(tt(r, c), m(r, c), 1.0e-4F)) {
                return false;
            }
        }
    }

    const simdette::fmat3 id = simdette::fmat3::identity();
    const simdette::fvec3 idv = id * w;
    if (!approx(idv.x, w.x, 1.0e-5F) || !approx(idv.y, w.y, 1.0e-5F) || !approx(idv.z, w.z, 1.0e-5F)) {
        return false;
    }

    const float det = simdette::determinant(m);
    if (finite(det) && simdette::abs(det) > 5.0e-3F) {
        const simdette::fmat3 inv = simdette::inverse(m);
        const simdette::fmat3 maybe_i = inv * m;
        if (!approx(maybe_i(0, 0), 1.0F, 8.0e-2F) || !approx(maybe_i(1, 1), 1.0F, 8.0e-2F)
            || !approx(maybe_i(2, 2), 1.0F, 8.0e-2F)) {
            return false;
        }
    }

    return true;
}

} // namespace

int main() {
    const std::array<std::string_view,4> corpus{"","vector","matrix-invariant",std::string_view("\x00\x01\x02\x7F\xFF",5)};
    for(auto input:corpus)if(!fuzz_target(reinterpret_cast<const uint8_t*>(input.data()),input.size()))return 1;
    std::mt19937 rng(0x53494d44u);
    std::array<uint8_t,128> input{};
    for(unsigned i=0;i<5000;++i){
        std::size_t n=rng()%129;
        for(std::size_t j=0;j<n;++j)input[j]=static_cast<uint8_t>(rng());
        if(!fuzz_target(input.data(),n)){std::fprintf(stderr,"linalg invariant failed at seed iteration %u\n",i);return 1;}
    }
    std::puts("linalg invariants: 5004 cases passed");
    return 0;
}
