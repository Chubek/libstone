#include "millstone.h"

#define MULIB_GLX_PATH_MAX_POINTS MLVM_GRAPHICS_MAX_POINTS
#include "mulib-glx-raster.h"
#include "mulib-glx-svg.h"

struct mlvm_graphics_path {
    mulib_glx_path_t native;
};

mlvm_graphics_path *mlvm_graphics_path_new(void)
{
    return calloc(1, sizeof(mlvm_graphics_path));
}

void mlvm_graphics_path_free(mlvm_graphics_path *path)
{
    if (path) {
        mulib_glx_path_free(&path->native);
        free(path);
    }
}

int mlvm_graphics_path_parse(mlvm_graphics_path *path, const char *svg, size_t length)
{
    return mulib_glx_svg_path_n(&path->native, svg, length);
}

int mlvm_graphics_path_append(mlvm_graphics_path *path, double x, double y, int move)
{
    return mulib_glx_path_add(&path->native, x, y, move);
}

size_t mlvm_graphics_path_count(const mlvm_graphics_path *path)
{
    return path->native.n;
}

void mlvm_graphics_path_point(const mlvm_graphics_path *path, size_t index,
                              double *x, double *y, int *move)
{
    *x = path->native.p[index].x;
    *y = path->native.p[index].y;
    *move = path->native.move[index];
}

int mlvm_graphics_fill(uint32_t *pixels, int width, int height,
                       int clip_x, int clip_y, int clip_width, int clip_height,
                       const mlvm_graphics_path *path, uint32_t color,
                       int evenodd, unsigned samples)
{
    mgx_surface surface;
    if (!mgx_wrap(&surface, pixels, (size_t)width, width, height))
        return 0;
    surface.clip = (mgx_rect){clip_x, clip_y, clip_width, clip_height};
    return mulib_glx_raster_fill_checked(&surface, &path->native, color, evenodd, samples);
}
