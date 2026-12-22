#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace quotex::math_font {

// Indices into MathConstants::values, in OpenType MathConstants order.
enum class Constant : std::size_t {
    math_leading = 0, axis_height = 1, accent_base_height = 2,
    flattened_accent_base_height = 3, subscript_shift_down = 4,
    superscript_shift_up = 7, sub_superscript_gap_min = 11,
    fraction_numerator_shift_up = 28, fraction_denominator_shift_down = 30,
    fraction_rule_thickness = 34, radical_vertical_gap = 45,
    radical_rule_thickness = 47
};

struct MathConstants {
    std::int16_t script_percent_scale_down;
    std::int16_t script_script_percent_scale_down;
    std::uint16_t delimited_sub_formula_min_height;
    std::uint16_t display_operator_min_height;
    // All 51 MathValueRecords, in OpenType order, in font design units.
    std::array<std::int16_t, 51> values;
    std::uint16_t radical_degree_bottom_raise_percent;

    std::int16_t get(Constant c) const { return values.at(static_cast<std::size_t>(c)); }
};

enum class Result { ok, invalid_font, missing_math, malformed_math, unsupported };

// Read the MATH 1.0 MathConstants from a standalone SFNT or a TTC face.
// The input is borrowed only during this call; output is unchanged on failure.
// Device/variation adjustments are not evaluated: any present adjustment
// produces unsupported rather than returning potentially incorrect values.
// Other MATH subtables, checksums, and overall font validity are not checked.
Result read_constants(std::span<const std::uint8_t> font, unsigned face_index,
                      MathConstants& output);

} // namespace quotex::math_font
