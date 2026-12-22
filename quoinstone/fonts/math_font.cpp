#include "math_font.h"
#include "mulib-sfnt.h"

namespace quotex::math_font {
namespace {
bool u16(mulib_typecore_slice_t s, std::size_t offset, std::uint16_t& value) {
    return mulib_typecore_read16be(s, offset, &value) != 0;
}

std::int16_t signed16(std::uint16_t n) {
    // Avoid implementation-defined conversion of an out-of-range unsigned value.
    return static_cast<std::int16_t>(n < 0x8000 ? static_cast<int>(n)
                                                : static_cast<int>(n) - 0x10000);
}
}

Result read_constants(std::span<const std::uint8_t> font, unsigned face_index,
                      MathConstants& output) {
    mulib_sfnt_face_t face{};
    if (!mulib_sfnt_open_face(&face, font.data(), font.size(), face_index))
        return Result::invalid_font;
    mulib_typecore_slice_t table{};
    if (!mulib_sfnt_face_table(&face, "MATH", &table))
        return Result::missing_math;
    std::uint16_t major, minor, offset;
    if (!u16(table, 0, major) || !u16(table, 2, minor) ||
        !u16(table, 4, offset) || table.size < 10)
        return Result::malformed_math;
    if (major != 1 || minor != 0) return Result::unsupported;
    constexpr std::size_t constants_size = 8 + 51 * 4 + 2;
    if (offset < 10 || offset > table.size || constants_size > table.size - offset)
        return Result::malformed_math;
    MathConstants result{};
    std::uint16_t n;
    u16(table, offset, n); result.script_percent_scale_down = signed16(n);
    u16(table, offset + 2, n); result.script_script_percent_scale_down = signed16(n);
    u16(table, offset + 4, result.delimited_sub_formula_min_height);
    u16(table, offset + 6, result.display_operator_min_height);
    for (std::size_t i = 0; i < result.values.size(); ++i) {
        std::uint16_t adjustment;
        u16(table, offset + 8 + i * 4, n);
        u16(table, offset + 10 + i * 4, adjustment);
        result.values[i] = signed16(n);
        if (adjustment) return Result::unsupported;
    }
    u16(table, offset + 212, result.radical_degree_bottom_raise_percent);
    output = result;
    return Result::ok;
}
} // namespace quotex::math_font
