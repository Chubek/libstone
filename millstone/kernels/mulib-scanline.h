/** @file mulib-scanline.h
 * @brief Sorted crossings, nonzero and parity fills with 4x4 coverage.
 * Static inline C11. See manual/canvas.md for contracts and limits.
 */
#ifndef MULIB_SCANLINE_H
#define MULIB_SCANLINE_H
#include "mulib-canvas-path.h"
#include "mulib-region.h"
#include <stdlib.h>
#include <string.h>
typedef struct { double x; int direction; } mulib_crossing;
typedef enum { MULIB_NONZERO, MULIB_EVEN_ODD } mulib_fill_rule;

static inline int mulib_cross_cmp_(const void *a,const void *b)
{
    double x=((const mulib_crossing *)a)->x,y=((const mulib_crossing *)b)->x;
    return (x>y)-(x<y);
}

static inline void mulib_cross_add_(mulib_xy a,mulib_xy b,double y,
                                    mulib_crossing *cross,size_t *n)
{
    if ((a.y>y)==(b.y>y)) return;
    mulib_crossing c={a.x+(b.x-a.x)*((y-a.y)/(b.y-a.y)),b.y>a.y?1:-1};
    cross[(*n)++]=c;
}

/* Requires 2*count crossings and box width bytes. Close open contours for fill. */
static inline void mulib_scanline(const mulib_canvas_path *p,mulib_fill_rule rule,
    mulib_box box,int row,mulib_crossing *cross,uint8_t *coverage)
{
    if (!p||!cross||!coverage||!mulib_box_nonempty(box)||box.x0<0||
        box.x1>1000000||p->count>1048576) return;
    memset(coverage,0,(size_t)(box.x1-box.x0));
    for (int sy=0;sy<4;sy++) {
        double y=row+(sy+0.5)/4;
        size_t n=0;
        mulib_xy origin={0,0};
        for (size_t i=0;i<p->count;i++) {
            mulib_edge e=p->edges[i];
            if (e.start) origin=e.a;
            mulib_cross_add_(e.a,e.b,y,cross,&n);
            if (!e.close && (i+1==p->count||p->edges[i+1].start))
                mulib_cross_add_(e.b,origin,y,cross,&n);
        }
        qsort(cross,n,sizeof(*cross),mulib_cross_cmp_);
        int winding=0;
        for (size_t i=0;i+1<n;i++) {
            winding+=cross[i].direction;
            if (rule==MULIB_EVEN_ODD ? winding%2==0 : winding==0) continue;
            double left=fmax(box.x0,cross[i].x),right=fmin(box.x1,cross[i+1].x);
            if (right<=left) continue;
            int first=(int)ceil(4*left-0.5),end=(int)ceil(4*right-0.5);
            for (int k=first;k<end;k++) coverage[k/4-box.x0]++;
        }
    }
}
#endif
