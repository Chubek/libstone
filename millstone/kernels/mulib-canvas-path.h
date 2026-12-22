/** @file mulib-canvas-path.h
 * @brief Bounded multi-contour paths with device-space cubic flattening.
 * Static inline C11. See manual/canvas.md for contracts and limits.
 */
#ifndef MULIB_CANVAS_PATH_H
#define MULIB_CANVAS_PATH_H
#include "mulib-bezier.h"
typedef struct { mulib_xy a,b; unsigned start,close; } mulib_edge;
/* Stroke-only contour: a is the dot center and b gives the cap direction.
 * If they coincide the dot has no defined orientation. */
enum { MULIB_STROKE_DOT = 2 };
typedef struct {
    mulib_edge *edges;
    size_t count,capacity,first;
    mulib_xy origin,current;
    int open;
} mulib_canvas_path;

static inline void mulib_path_reset_edges(mulib_canvas_path *p)
{
    p->first=p->count=0;
    p->open=0;
}

static inline int mulib_path_begin_at(mulib_canvas_path *p,mulib_xy v)
{
    if (!p||!mulib_xy_valid(v)) return 0;
    p->first=p->count;
    p->origin=p->current=v;
    p->open=1;
    return 1;
}

static inline int mulib_path_segment(mulib_canvas_path *p,mulib_xy v)
{
    if (!p||!p->open||!p->edges||p->count>=p->capacity||!mulib_xy_valid(v)) return 0;
    if (p->current.x==v.x && p->current.y==v.y) return 1;
    mulib_edge e={p->current,v,p->count==p->first,0};
    p->edges[p->count++]=e;
    p->current=v;
    return 1;
}

static inline int mulib_path_stroke_dot(mulib_canvas_path *p,mulib_xy center,mulib_xy direction)
{
    if (!p||!p->edges||p->count>=p->capacity||
        !mulib_xy_valid(center)||!mulib_xy_valid(direction)) return 0;
    mulib_edge e={center,direction,MULIB_STROKE_DOT,0};
    p->edges[p->count++]=e;
    p->open=0;
    return 1;
}

static inline int mulib_path_finish_contour(mulib_canvas_path *p)
{
    if (!p||!p->open||p->count==p->first) return 0;
    if ((p->current.x!=p->origin.x || p->current.y!=p->origin.y) &&
        !mulib_path_segment(p,p->origin)) return 0;
    p->edges[p->count-1].close=1;
    p->open=0;
    return 1;
}

static inline int mulib_path_curve(mulib_canvas_path *p,mulib_xy a,mulib_xy b,
                                   mulib_xy end,double tolerance)
{
    if (!p||!p->open) return 0;
    mulib_xy points[1024];
    size_t n=mulib_bezier_flatten(p->current,a,b,end,tolerance,points,1024);
    if (!n||n>p->capacity-p->count) return 0;
    for (size_t i=0;i<n;i++) if (!mulib_path_segment(p,points[i])) return 0;
    return 1;
}
#endif
