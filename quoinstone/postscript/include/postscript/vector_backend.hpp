#pragma once

#include <postscript/output.hpp>

namespace quoinstone::postscript {

// Millstone preview for recorded fills, clips, strokes, tiling patterns and
// device-color function-based, axial and radial shadings. Recorded non-device
// solid colors are resolved in the interpreter. Unsupported paint throws.
// The opaque RGB output has a white background; dimensions are rounded up
// from page points and DPI. Curves are flattened to 0.25 device pixels.
class MillstoneRasterizer final : public Rasterizer {
public:
    RasterPage rasterize(const RecordedPage& page) override;
};

} // namespace quoinstone::postscript
