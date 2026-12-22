#pragma once

#include "math_font.h"
#include <postscript/math.hpp>

namespace quotex::math_font {

// Reads MATH and head.unitsPerEm from the same SFNT/TTC face. Like
// read_constants, neither output is modified on failure.
Result read_font(std::span<const std::uint8_t> font, unsigned face_index,
                 MathConstants& constants, std::uint16_t& units_per_em);

// A deliberately limited font-aware semantic typesetter. Supports atoms, rows,
// fractions and scripts; other constructs throw. Metrics and marks are in the
// same units as size. The measure callback must shape with this same font face.
quoinstone::postscript::math::Box typeset(
    const quoinstone::postscript::math::Formula& formula, double size,
    const quoinstone::postscript::math::Measure& measure,
    const MathConstants& constants, std::uint16_t units_per_em);

} // namespace quotex::math_font
