#ifndef MLVM_GRAPHICS_MILLSTONE_H
#define MLVM_GRAPHICS_MILLSTONE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { MLVM_GRAPHICS_MAX_POINTS = 16384 };
typedef struct mlvm_graphics_path mlvm_graphics_path;

mlvm_graphics_path *mlvm_graphics_path_new(void);
void mlvm_graphics_path_free(mlvm_graphics_path *path);
int mlvm_graphics_path_parse(mlvm_graphics_path *path, const char *svg, size_t length);
int mlvm_graphics_path_append(mlvm_graphics_path *path, double x, double y, int move);
size_t mlvm_graphics_path_count(const mlvm_graphics_path *path);
void mlvm_graphics_path_point(const mlvm_graphics_path *path, size_t index,
                              double *x, double *y, int *move);
int mlvm_graphics_fill(uint32_t *pixels, int width, int height,
                       int clip_x, int clip_y, int clip_width, int clip_height,
                       const mlvm_graphics_path *path, uint32_t color,
                       int evenodd, unsigned samples);

#ifdef __cplusplus
}
#endif
#endif
