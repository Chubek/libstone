/** @file mulib-region.h
 * @brief Half-open integer boxes and disjoint rectangle subtraction.
 * Static inline C11. See manual/canvas.md for contracts and limits.
 */
#ifndef MULIB_REGION_H
#define MULIB_REGION_H
typedef struct { int x0,y0,x1,y1; } mulib_box;
static inline int mulib_box_nonempty(mulib_box a)
{
    return a.x0<a.x1 && a.y0<a.y1;
}

static inline mulib_box mulib_box_intersect(mulib_box a,mulib_box b)
{
    if (a.x0<b.x0) a.x0=b.x0;
    if (a.y0<b.y0) a.y0=b.y0;
    if (a.x1>b.x1) a.x1=b.x1;
    if (a.y1>b.y1) a.y1=b.y1;
    return a;
}

static inline int mulib_region_subtract(mulib_box a,mulib_box b,mulib_box out[4])
{
    if (!out || !mulib_box_nonempty(a)) return 0;
    b=mulib_box_intersect(a,b);
    if (!mulib_box_nonempty(b)) { out[0]=a; return 1; }
    mulib_box pieces[]={{a.x0,a.y0,a.x1,b.y0},{a.x0,b.y1,a.x1,a.y1},
                        {a.x0,b.y0,b.x0,b.y1},{b.x1,b.y0,a.x1,b.y1}};
    int n=0;
    for (int i=0;i<4;i++) if (mulib_box_nonempty(pieces[i])) out[n++]=pieces[i];
    return n;
}
#endif
