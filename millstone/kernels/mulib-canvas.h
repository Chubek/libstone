/** @file mulib-canvas.h
 * @brief Stateful vector drawing with affine paths and device clipping.
 * Static inline C11. See manual/canvas.md for contracts and limits.
 */
#ifndef MULIB_CANVAS_H
#define MULIB_CANVAS_H
#include "mulib-clip.h"
#include "mulib-stroker.h"
#include "mulib-raster.h"
typedef struct {
    mulib_affine matrix;
    mulib_pattern source;
    mulib_pen pen;
    mulib_box clip;
    mulib_pd op;
    mulib_fill_rule rule;
    double tolerance;
} mulib_canvas_state;

typedef struct {
    mulib_surface *target;
    mulib_canvas_path path;
    mulib_canvas_state state,saved[16];
    unsigned depth;
} mulib_canvas;

static inline int mulib_canvas_init(mulib_canvas *c,mulib_surface *s,
                                     mulib_edge *edges,size_t capacity)
{
    if (!c||!s||!edges||!capacity||capacity>1048576) return 0;
    mulib_affine identity={1,0,0,1,0,0};
    mulib_pen pen={1,0,0,10,MULIB_CAP_BUTT,MULIB_JOIN_MITER};
    mulib_canvas_path path={edges,0,capacity,0,{0,0},{0,0},0};
    mulib_canvas_state state={identity,mulib_solid(0xff000000u),pen,s->bounds,
                              MULIB_PD_OVER,MULIB_NONZERO,0.2};
    c->target=s; c->depth=0; c->state=state; c->path=path;
    return 1;
}

static inline int mulib_canvas_save(mulib_canvas *c)
{
    if (c->depth==16) return 0;
    c->saved[c->depth++]=c->state;
    return 1;
}

static inline int mulib_canvas_restore(mulib_canvas *c)
{
    if (!c->depth) return 0;
    c->state=c->saved[--c->depth];
    return 1;
}

static inline void mulib_canvas_transform(mulib_canvas *c,mulib_affine m)
{
    c->state.matrix=mulib_affine_mul(c->state.matrix,m);
}

static inline void mulib_canvas_translate(mulib_canvas *c,double x,double y)
{
    mulib_affine t={1,0,0,1,x,y};
    mulib_canvas_transform(c,t);
}

static inline void mulib_canvas_rotate(mulib_canvas *c,double a)
{
    mulib_affine r={cos(a),sin(a),-sin(a),cos(a),0,0};
    mulib_canvas_transform(c,r);
}

static inline void mulib_canvas_clip(mulib_canvas *c,mulib_box b)
{
    c->state.clip=mulib_box_intersect(c->state.clip,b);
}

static inline mulib_xy mulib_canvas_point(const mulib_canvas *c,double x,double y)
{
    mulib_xy p={x,y};
    return mulib_map_xy(c->state.matrix,p);
}

static inline int mulib_canvas_move(mulib_canvas *c,double x,double y)
{
    return mulib_path_begin_at(&c->path,mulib_canvas_point(c,x,y));
}

static inline int mulib_canvas_line(mulib_canvas *c,double x,double y)
{
    return mulib_path_segment(&c->path,mulib_canvas_point(c,x,y));
}

static inline int mulib_canvas_close(mulib_canvas *c)
{
    return mulib_path_finish_contour(&c->path);
}

static inline int mulib_canvas_cubic(mulib_canvas *c,double ax,double ay,
                                     double bx,double by,double x,double y)
{
    return mulib_path_curve(&c->path,mulib_canvas_point(c,ax,ay),
        mulib_canvas_point(c,bx,by),mulib_canvas_point(c,x,y),c->state.tolerance);
}

static inline int mulib_canvas_rect(mulib_canvas *c,double x,double y,double w,double h)
{
    mulib_canvas_path old=c->path;
    if (mulib_canvas_move(c,x,y)&&mulib_canvas_line(c,x+w,y)&&
        mulib_canvas_line(c,x+w,y+h)&&mulib_canvas_line(c,x,y+h)&&
        mulib_canvas_close(c)) return 1;
    c->path=old;
    return 0;
}

static inline void mulib_canvas_paint(mulib_canvas *c)
{
    mulib_box b=mulib_box_intersect(c->state.clip,c->target->bounds);
    for (int y=b.y0;y<b.y1;y++) for (int x=b.x0;x<b.x1;x++)
        mulib_surface_blend(c->target,x,y,&c->state.source,c->state.op,255);
}

static inline int mulib_canvas_fill(mulib_canvas *c,int preserve)
{
    if (!mulib_raster(c->target,&c->path,c->state.clip,&c->state.source,
                      c->state.op,c->state.rule)) return 0;
    if (!preserve) mulib_path_reset_edges(&c->path);
    return 1;
}

static inline int mulib_canvas_stroke(mulib_canvas *c,mulib_edge *scratch,
                                       size_t capacity,int preserve)
{
    if (!scratch||scratch==c->path.edges||!capacity||capacity>1048576) return 0;
    mulib_canvas_path out={scratch,0,capacity,0,{0,0},{0,0},0};
    if (!mulib_stroke_outline(&c->path,c->state.pen,&out)||
        !mulib_raster(c->target,&out,c->state.clip,&c->state.source,
                      c->state.op,MULIB_NONZERO)) return 0;
    if (!preserve) mulib_path_reset_edges(&c->path);
    return 1;
}
#endif
