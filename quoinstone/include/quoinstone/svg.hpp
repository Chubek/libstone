#pragma once

#include <quoinstone/graphics.hpp>
#include <string_view>

namespace quoinstone::graphics {

// Import a standalone SVG with an absolute viewport or a viewBox. A viewBox
// supplies natural dimensions for omitted viewport lengths. CSS px use
// 96 px/in; the result uses PDF points with the baseline at the bottom edge.
// Supports basic shapes, compound paths, transforms and opaque solid paint.
// The drawing contains only Paint operations with transforms applied.
// Throws std::invalid_argument for malformed or unsupported SVG and
// std::length_error for input exceeding the import or drawing limits.
Drawing import_svg(std::string_view source);

}
