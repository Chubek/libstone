/** @file mulib-stroker.h
 * @brief Stroke outlines with selectable caps, joins and paired dashes.
 * Static inline C11. See manual/canvas.md for contracts and limits.
 */
#ifndef MULIB_STROKER_H
#define MULIB_STROKER_H
#include "mulib-canvas-path.h"
typedef enum { MULIB_CAP_BUTT, MULIB_CAP_ROUND, MULIB_CAP_SQUARE } mulib_cap;
typedef enum { MULIB_JOIN_ROUND, MULIB_JOIN_BEVEL, MULIB_JOIN_MITER } mulib_join;
typedef struct {
    double width,on,off,miter_limit;
    mulib_cap cap;
    mulib_join join;
} mulib_pen;

/* Emit consistently oriented contours so nonzero fill unions all pieces. */
static inline int mulib_pen_polygon_(mulib_canvas_path *p,mulib_xy *v,int n)
{
    double area=0;
    for (int i=0;i<n;i++) {
        mulib_xy a=v[i],b=v[(i+1)%n];
        area+=a.x*b.y-b.x*a.y;
    }
    if (!mulib_path_begin_at(p,v[0])) return 0;
    for (int i=1;i<n;i++) if (!mulib_path_segment(p,v[area<0?n-i:i])) return 0;
    return mulib_path_finish_contour(p);
}

static inline int mulib_pen_disk_(mulib_canvas_path *p,mulib_xy c,double r)
{
    int n=(int)fmin(512,ceil(8+6*sqrt(r)));
    for (int i=0;i<n;i++) {
        double a=6.283185307179586*i/n;
        mulib_xy v={c.x+r*cos(a),c.y+r*sin(a)};
        if (!(i?mulib_path_segment(p,v):mulib_path_begin_at(p,v))) return 0;
    }
    return mulib_path_finish_contour(p);
}

static inline int mulib_pen_join_(mulib_canvas_path *p,mulib_edge e,mulib_edge f,
                                  mulib_pen pen)
{
    double r=pen.width/2;
    if (pen.join==MULIB_JOIN_ROUND) return mulib_pen_disk_(p,e.b,r);
    double x=e.b.x-e.a.x,y=e.b.y-e.a.y,u=f.b.x-f.a.x,v=f.b.y-f.a.y;
    double a=hypot(x,y),b=hypot(u,v);
    if (!a||!b) return 1;
    x/=a; y/=a; u/=b; v/=b;
    double sign=x*v-y*u>0?-r:r,den=1+x*u+y*v;
    mulib_xy c=e.b,points[]={c,{c.x-sign*y,c.y+sign*x},{c.x-sign*v,c.y+sign*u}};
    if (pen.join==MULIB_JOIN_MITER && den>1e-12 && sqrt(2/den)<=pen.miter_limit) {
        mulib_xy m={c.x-sign*(y+v)/den,c.y+sign*(x+u)/den};
        mulib_xy quad[]={c,points[1],m,points[2]};
        return mulib_pen_polygon_(p,quad,4);
    }
    return mulib_pen_polygon_(p,points,3);
}

static inline int mulib_stroke_outline(const mulib_canvas_path *src,mulib_pen pen,
                                        mulib_canvas_path *dst)
{
    if (!src||!dst||src==dst||!(pen.width>0&&pen.width<=1e6) ||
        !(pen.on>=0&&pen.off>=0&&pen.on<=1e7&&pen.off<=1e7) ||
        ((pen.on==0)!=(pen.off==0))) return 0;
    if (pen.on && (pen.on+pen.off<=pen.on || pen.on+pen.off<=pen.off)) return 0;
    mulib_path_reset_edges(dst);
    double r=pen.width/2,phase=0,period=pen.on+pen.off;
    size_t end=0,first=0;
    for (size_t i=0;i<src->count;i++) {
        mulib_edge e=src->edges[i];
        if (e.start==MULIB_STROKE_DOT) {
            double x=e.b.x-e.a.x,y=e.b.y-e.a.y,len=hypot(x,y);
            if (pen.cap==MULIB_CAP_ROUND && !mulib_pen_disk_(dst,e.a,r)) return 0;
            if (pen.cap==MULIB_CAP_SQUARE && len>0) {
                x*=r/len; y*=r/len;
                mulib_xy poly[]={{e.a.x+x-y,e.a.y+y+x},{e.a.x-x-y,e.a.y-y+x},
                                 {e.a.x-x+y,e.a.y-y-x},{e.a.x+x+y,e.a.y+y-x}};
                if (!mulib_pen_polygon_(dst,poly,4)) return 0;
            }
            continue;
        }
        if (e.start) {
            first=end=i; phase=0;
            while (end+1<src->count&&!src->edges[end+1].start) end++;
        }
        int closed=src->edges[end].close;
        double x=e.b.x-e.a.x,y=e.b.y-e.a.y,len=hypot(x,y);
        if (!len) continue;
        x/=len; y/=len;
        for (double t=0;t<len;) {
            int draw=!period||phase<pen.on;
            double stop=period?fmin(len,t+((draw?pen.on:period)-phase)):len;
            if (stop<=t) return 0;
            if (draw) {
                int left=period||(!closed&&i==first),right=period||(!closed&&i==end);
                double l=t-(left&&pen.cap==MULIB_CAP_SQUARE?r:0);
                double h=stop+(right&&pen.cap==MULIB_CAP_SQUARE?r:0);
                mulib_xy a={e.a.x+l*x,e.a.y+l*y},b={e.a.x+h*x,e.a.y+h*y};
                mulib_xy poly[]={{a.x+r*y,a.y-r*x},{b.x+r*y,b.y-r*x},
                                 {b.x-r*y,b.y+r*x},{a.x-r*y,a.y+r*x}};
                if (!mulib_pen_polygon_(dst,poly,4)) return 0;
                if (pen.cap==MULIB_CAP_ROUND &&
                    ((left&&!mulib_pen_disk_(dst,a,r))||(right&&!mulib_pen_disk_(dst,b,r))))
                    return 0;
            }
            if (period) {
                phase=stop<len?(draw?pen.on:0):fmod(phase+(stop-t),period);
            }
            t=stop;
        }
        if (!period && (i<end||closed) &&
            !mulib_pen_join_(dst,e,src->edges[i<end?i+1:first],pen)) return 0;
    }
    return 1;
}
#endif
