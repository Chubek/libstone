#include "regexppc/runtime.hpp"
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>
#if defined(__linux__)
#include <sys/mman.h>
#include <unistd.h>
#endif

static const unsigned char* scalar(const unsigned char* p, const unsigned char* end,
                                   unsigned char lo, unsigned char hi) {
    while (p != end && *p >= lo && *p <= hi) ++p;
    return p;
}

int main() {
    constexpr std::size_t width = xsimd::batch<std::uint8_t>::size;
    std::vector<unsigned char> data(3 * width + 3);
    std::mt19937 rng(193);
    for (unsigned lo = 0; lo < 256; lo += 17) {
        for (unsigned hi = 0; hi < 256; hi += 15) {
            for (std::size_t offset = 0; offset < 3; ++offset) {
                for (std::size_t len = 0; len <= 3 * width; ++len) {
                    for (auto& c : data) c = static_cast<unsigned char>(rng());
                    const auto* p = data.data() + offset;
                    assert(regexppc::skip_run(p, p + len, lo, hi) ==
                           scalar(p, p + len, lo, hi));
                }
            }
        }
    }
    for (std::size_t pos = 0; pos < data.size(); ++pos) {
        std::fill(data.begin(), data.end(), 128);
        data[pos] = 127;
        const auto* p = data.data();
        assert(regexppc::skip_run(p, p + data.size(), 128, 128) == p + pos);
    }
#if defined(__linux__)
    const long page = sysconf(_SC_PAGESIZE);
    assert(page > 0);
    auto* mem = static_cast<unsigned char*>(mmap(nullptr, 2 * page, PROT_READ | PROT_WRITE,
                                                  MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    assert(mem != MAP_FAILED);
    assert(mprotect(mem + page, page, PROT_NONE) == 0);
    std::fill(mem, mem + page, 42);
    for (std::size_t len = 0; len <= 2 * width && len <= static_cast<std::size_t>(page); ++len) {
        auto* p = mem + page - len;
        assert(regexppc::skip_run(p, mem + page, 42, 42) == mem + page);
        if (len) {
            p[len - 1] = 43;
            assert(regexppc::skip_run(p, mem + page, 42, 42) == mem + page - 1);
            p[len - 1] = 42;
        }
    }
    assert(munmap(mem, 2 * page) == 0);
#endif
}
