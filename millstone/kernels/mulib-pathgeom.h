/** @file mulib-pathgeom.h
 * @brief Caller-owned double-precision vector paths.
 *
 * Commands retain move-only contours and explicit closes. Define storage by
 * initializing a path with a command array and capacity. No allocation.
 * Transform and flatten replace the destination only on success; source and
 * destination storage must not overlap. Flatten tolerance is measured in the
 * source coordinate system; transform first for device-space flatness.
 */
#ifndef MULIB_PATHGEOM_H
#define MULIB_PATHGEOM_H
#include "mulib-bezier.h"

typedef enum {
    MULIB_PATHGEOM_MOVE, MULIB_PATHGEOM_LINE,
    MULIB_PATHGEOM_CUBIC, MULIB_PATHGEOM_CLOSE
} mulib_pathgeom_op;

typedef struct {
    mulib_pathgeom_op op;
    /* MOVE/LINE: p[0]; CUBIC: two controls and endpoint. */
    mulib_xy p[3];
} mulib_pathgeom_command;

typedef struct {
    mulib_pathgeom_command *commands;
    size_t count, capacity;
} mulib_pathgeom;

static inline int mulib_pathgeom_append(mulib_pathgeom *path,
                                        mulib_pathgeom_command command)
{
    size_t n, i;
    if (!path || !path->commands || path->count >= path->capacity) return 0;
    switch (command.op) {
    case MULIB_PATHGEOM_MOVE: case MULIB_PATHGEOM_LINE: n = 1; break;
    case MULIB_PATHGEOM_CUBIC: n = 3; break;
    case MULIB_PATHGEOM_CLOSE: n = 0; break;
    default: return 0;
    }
    for (i = 0; i < n; ++i)
        if (!mulib_xy_valid(command.p[i])) return 0;
    /* A close leaves the contour origin as the current point. */
    if (command.op != MULIB_PATHGEOM_MOVE &&
        (!path->count || path->commands[0].op != MULIB_PATHGEOM_MOVE)) return 0;
    path->commands[path->count++] = command;
    return 1;
}

/* Destination and source must have disjoint command arrays. */
static inline int mulib_pathgeom_transform(const mulib_pathgeom *src,
                                           mulib_affine matrix,
                                           mulib_pathgeom *dst)
{
    size_t i, j, n;
    if (!src || !dst || src == dst || src->count > src->capacity ||
        src->count > dst->capacity || (src->count && (!src->commands || !dst->commands)) ||
        (src->commands && src->commands == dst->commands)) return 0;
    for (i = 0; i < src->count; ++i) {
        mulib_pathgeom_op op = src->commands[i].op;
        if (op == MULIB_PATHGEOM_CUBIC) n = 3;
        else if (op == MULIB_PATHGEOM_MOVE || op == MULIB_PATHGEOM_LINE) n = 1;
        else if (op == MULIB_PATHGEOM_CLOSE) n = 0;
        else return 0;
        for (j = 0; j < n; ++j)
            if (!mulib_xy_valid(mulib_map_xy(matrix, src->commands[i].p[j]))) return 0;
    }
    for (i = 0; i < src->count; ++i) {
        mulib_pathgeom_command c = src->commands[i];
        n = c.op == MULIB_PATHGEOM_CUBIC ? 3 :
            (c.op == MULIB_PATHGEOM_CLOSE ? 0 : 1);
        for (j = 0; j < n; ++j) c.p[j] = mulib_map_xy(matrix, c.p[j]);
        dst->commands[i] = c;
    }
    dst->count = src->count;
    return 1;
}

/* Each cubic is limited to 1024 output segments, as in mulib-canvas-path. */
static inline int mulib_pathgeom_flatten(const mulib_pathgeom *src,
                                         double tolerance, mulib_pathgeom *dst)
{
    size_t pass, i, count, j;
    mulib_xy current = {0, 0}, origin = {0, 0}, points[1024];
    int have_current;
    if (!src || !dst || src == dst || src->count > src->capacity ||
        !(tolerance > 0) || !isfinite(tolerance) ||
        (src->count && (!src->commands || !dst->commands)) ||
        (src->commands && src->commands == dst->commands)) return 0;
    for (pass = 0; pass < 2; ++pass) {
        count = 0; have_current = 0;
        for (i = 0; i < src->count; ++i) {
            mulib_pathgeom_command c = src->commands[i];
            size_t n = 1;
            if (c.op == MULIB_PATHGEOM_MOVE) {
                if (!mulib_xy_valid(c.p[0])) return 0;
                origin = current = c.p[0]; have_current = 1;
            } else if (c.op == MULIB_PATHGEOM_LINE) {
                if (!have_current || !mulib_xy_valid(c.p[0])) return 0;
                current = c.p[0];
            } else if (c.op == MULIB_PATHGEOM_CLOSE) {
                if (!have_current) return 0;
                current = origin;
            } else if (c.op == MULIB_PATHGEOM_CUBIC) {
                if (!have_current) return 0;
                n = mulib_bezier_flatten(current, c.p[0], c.p[1], c.p[2],
                                         tolerance, points, 1024);
                if (!n) return 0;
                current = c.p[2];
            } else return 0;
            if (n > dst->capacity - count) return 0;
            if (pass) {
                if (c.op == MULIB_PATHGEOM_CUBIC) {
                    c.op = MULIB_PATHGEOM_LINE;
                    for (j = 0; j < n; ++j) {
                        c.p[0] = points[j];
                        dst->commands[count + j] = c;
                    }
                } else dst->commands[count] = c;
            }
            count += n;
        }
    }
    dst->count = count;
    return 1;
}
#endif
