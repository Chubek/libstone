#pragma once
#include <bit>
#include <cstddef>
namespace shiba30 {
enum class data_model { ilp32, lp64, llp64 };
struct target {
    data_model model = data_model::lp64;
    std::endian order = std::endian::little;
    std::size_t wide_alignment = 8;
    constexpr std::size_t pointer_size() const { return model == data_model::ilp32 ? 4 : 8; }
    constexpr std::size_t long_size() const { return model == data_model::lp64 ? 8 : 4; }
};
} // namespace shiba30
