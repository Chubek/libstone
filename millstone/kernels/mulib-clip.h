/** @file mulib-clip.h
 * @brief Parametric line clipping against rectangular boundaries.
 * Static inline C11. See manual/canvas.md for contracts and limits.
 */
#ifndef MULIB_CLIP_H
#define MULIB_CLIP_H
#include "mulib-region.h"
#include "mulib-bezier.h"
static inline int mulib_clip_line(mulib_box box,mulib_xy *a,mulib_xy *b)
{
    if (!a||!b||!mulib_box_nonempty(box)||!mulib_xy_valid(*a)||!mulib_xy_valid(*b))
        return 0;
    double x=b->x-a->x,y=b->y-a->y,lo=0,hi=1;
    double p[]={-x,x,-y,y}, q[]={a->x-box.x0,box.x1-a->x,a->y-box.y0,box.y1-a->y};
    for (int i=0;i<4;i++) {
        if (p[i]==0) { if (q[i]<0) return 0; continue; }
        if (p[i]<0) lo=fmax(lo,q[i]/p[i]);
        else hi=fmin(hi,q[i]/p[i]);
        if (lo>hi) return 0;
    }
    b->x=a->x+hi*x; b->y=a->y+hi*y;
    a->x+=lo*x; a->y+=lo*y;
    return 1;
}
#endif
