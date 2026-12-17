#ifndef MLVM_GRAPHICS_H
#define MLVM_GRAPHICS_H

#include "../kernel.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t *pixels;
    int width;
    int height;
} mlvm_graphics_image;

/*
 * Return owned {status, operation, value, diagnostics} records (mlvm_k_free).
 * A NULL return indicates allocation failure. Arguments remain caller-owned.
 *
 * list_dialects: no payload required.
 * verify: payload is a scene with format "mlvm.vector.v1", width, height,
 *   and operations of the following forms, executed in order:
 *     {op:"vector.path", result:"name", svg:"M0 0 ..."}
 *     {op:"vector.clear", color:0xff112233}
 *     {op:"vector.fill", path:"name", color:0xff112233,
 *      rule:"nonzero"|"evenodd", samples:1..8}
 *   Colors are unsigned 32-bit straight ARGB integers. A path must be
 *   defined before use. Rule and samples default to nonzero and 4.
 *   The SVG subset is M/L/H/V/Q/C/Z (including relative commands).
 *   Extents are limited to 2048 pixels per axis; limits also bound
 *   operation count (1024), SVG bytes (256 KiB), flattened points
 *   (16384 per path, 65536 per scene), and estimated raster work.
 * lower: payload is {scene:<scene>, target:"cpu"|"compute"}.
 *   The value is a checked "mlvm.graphics.plan.v1" record, with flat
 *   path resources and ordered commands. The compute target describes
 *   storage-image dispatches; the reference executes them on the CPU.
 */
mlvm_k_value *mlvm_graphics_run(const char *operation, const mlvm_k_value *payload);

/*
 * Render a lowered plan. Supply an empty image; it stays empty on failure.
 * Success transfers tightly packed, top-left-origin straight ARGB pixels.
 * Surface contents start transparent. Use mlvm_graphics_image_free to release
 * the allocation and reset the image to empty.
 */
mlvm_k_value *mlvm_graphics_render(const mlvm_k_value *plan, mlvm_graphics_image *image);
void mlvm_graphics_image_free(mlvm_graphics_image *image);

#ifdef __cplusplus
}
#endif
#endif
