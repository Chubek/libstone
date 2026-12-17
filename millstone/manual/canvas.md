# Millstone software canvas

Run `make check-canvas` from millstone. The [example](../examples/mulib-canvas.c)
writes a P6 image to stdout and the target saves it as build/canvas.ppm.
The [regressions](../tests/test-canvas.c) include both optional bridges.
For the core, include mulib-canvas.h and link libm. The new kernels are
static inline C11. No Cairo, Pixman, window system or device is required.

## Storage and lifetime

Initialize a mulib_surface with mulib_surface_init. Pass a writable buffer,
its byte capacity, positive width and height up to one million, byte pitch and
format. Pitch must hold a row and capacity must cover height times pitch.
Unaligned rows are supported. Pixels are native integers, either premultiplied
0xAARRGGBB, opaque XRGB8888 or RGB565. Use mulib_rgba8 for straight input.
Opaque targets discard output alpha and keep the premultiplied channels.

On Linux, pass an already mapped mulib_drm_dumb_t and matching pixel format
to mulib_surface_drm. The adapter checks pitch, mapped length and bits per
pixel. The caller handles framebuffer registration, display ownership, KMS
presentation and synchronization. Finish drawing before presentation and
wait for scanout to release a buffer before reusing or unmapping it.

Initialize mulib_canvas with the surface and an array of 1 to 1048576 edges.
The canvas borrows all storage. Keep it alive, including any tile images
referenced by saved states. Use separate non-overlapping arrays for strokes
and tile sources. Do not concurrently mutate shared buffers or state.
No canvas teardown is required. Initialize all objects before use and pass
valid pointers. Boolean operations return 1 for success. Check each result.

## Drawing

- Set state.source to mulib_solid or a mulib_pattern. Linear gradients run
  from a to b. Radial gradients center on a with radius distance(a,b).
  Colors interpolate in premultiplied space with endpoint padding. Tiles
  repeat with nearest sampling. Coordinates are in device pixels.
- The current affine matrix transforms new path points. Matrices compose
  on the right. Save and restore hold up to 16 states, excluding geometry.
  Clips are intersecting half-open device rectangles. Paint uses the clip.
- Start each contour with mulib_canvas_move, then append lines or cubics.
  Close ends a nonempty contour. Rect adds an independent closed contour.
  Call mulib_path_reset_edges to discard a path. Coordinates after mapping
  must be finite within +/-10 million. Cubics use a device tolerance of
  0.2 by default, depth 18 and up to 1024 segments per command.
- Fill implicitly closes open contours. Set state.rule to MULIB_NONZERO or
  MULIB_EVEN_ODD. Stroke consumes separate caller scratch for its outlines.
  Set preserve to 1 to reuse a path after successful fill or stroke. Failure
  leaves the active path and target intact. Unused scratch may change.
- Pen widths and dash lengths are device pixels. Width must be positive
  and at most one million. Use zero on/off for solid strokes or two positive
  lengths up to ten million. Phase restarts per contour. Dashed pieces are
  capped separately at segment boundaries. Solid joins support bevel,
  round or miter with bevel fallback. Round geometry uses up to 512 sides.
  Zero-length edges are ignored. Increase scratch for curves and dashes.

## Lower-level kernels

mulib-affine and mulib-bezier provide inverse transforms and subdivision.
Flatten returns the number of points excluding the start, or zero on
failure. mulib-region subtracts rectangles into up to four disjoint pieces.
mulib-clip clips a line to the geometric boundary including the far edge.
mulib-tess triangulates a simple polygon with 3 to 65536 vertices, no holes
or repeated closing vertex. Supply n indices and n-2 triangles. Ear clipping
is independent of the fill rasterizer. Discard partial output on failure.

mulib-canvas-path stores flattened contours. mulib-stroker expands them
into consistently oriented polygons. mulib-raster allocates two crossings
per edge and one coverage byte per clipped column. mulib-scanline sorts
crossings for four subrows and samples four horizontal positions per pixel.
The resulting 16-sample mask interpolates between the destination and
the Porter-Duff result from mulib-composite. mulib-surface samples
mulib-pattern at pixel centers and writes through mulib-pixmap.
This reference renderer scans all edges per subrow. Restrict the clip for
large scenes. Standalone scanline calls require a nonnegative surface clip
and the same scratch sizes. No GPU commands are submitted.

## Optional bridges

Include mulib-canvas-vectgfx.h to append an existing parsed vectgfx path.
Link the [vectgfx implementation](mulib-vectgfx.md). The public
mulib_vectgfx_command_at accessor copies one command by zero-based index
and returns zero at end or on invalid arguments. Appending applies the
canvas transform and rolls back on capacity failure.

Include mulib-canvas-glyph.h and link [fontdraw](mulib-fontdraw.md) to cache
rasterized glyphs. Start each slot at zero. Use a distinct key for each
font, size, glyph and rendering configuration. A cache miss converts a
fontdraw bitmap to an owned alpha mask. The bitmap can then be released.
Show the glyph at a device-space baseline using the active source and
clip. Release every slot with mulib_canvas_glyph_clear. Shaping and font
selection remain with the existing glyph and font kernels.
