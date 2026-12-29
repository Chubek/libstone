#pragma once

#include "math_font.h"
#include <postscript/math.hpp>

namespace quotex::math_font {

// Reads MATH and head.unitsPerEm from the same SFNT/TTC face. Like
// read_constants, neither output is modified on failure.
Result read_font(std::span<const std::uint8_t> font, unsigned face_index,
                 MathConstants& constants, std::uint16_t& units_per_em);

// Convert design units to the shared layout's em-based parameters.
quoinstone::postscript::math::FontParameters parameters(
    const MathConstants& constants, std::uint16_t units_per_em);

// Compatibility adapter using the same builder as the modern engine.
// The measurement callback must measure the same font. For exact glyph IDs,
// variants and assemblies, supply FontServices to postscript::math::typeset.
quoinstone::postscript::math::Box typeset(
    const quoinstone::postscript::math::Formula& formula, double size,
    const quoinstone::postscript::math::Measure& measure,
    const MathConstants& constants, std::uint16_t units_per_em);

} // namespace quotex::math_font
