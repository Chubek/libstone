#include <simdette/core/batch.hpp>

#include <cstddef>

extern "C" std::size_t skemata_standard_ascii_prefix(
    const unsigned char *input, std::size_t size) noexcept {
    using Bytes = simdette::batch<unsigned char>;
    if constexpr (!Bytes::compiler_vector)
        return 0;

    constexpr std::size_t width = Bytes::width;
    constexpr std::size_t block_size = 4 * width;
    const Bytes high_bit(0x80);
    std::size_t offset = 0;
    for (; size - offset >= block_size; offset += block_size) {
        const auto *block = input + offset;
        const auto combined = Bytes::load_unaligned(block) |
                              Bytes::load_unaligned(block + width) |
                              Bytes::load_unaligned(block + 2 * width) |
                              Bytes::load_unaligned(block + 3 * width);
        if ((combined & high_bit).any())
            break;
    }
    return offset;
}
