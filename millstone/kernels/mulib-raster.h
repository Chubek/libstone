/** @file mulib-raster.h
 * @brief Clipped software path rendering into strided surfaces.
 * Static inline C11. See manual/canvas.md for contracts and limits.
 */
#ifndef MULIB_RASTER_H
#define MULIB_RASTER_H
#include "mulib-scanline.h"
#include "mulib-surface.h"
static inline int mulib_raster(mulib_surface *s,const mulib_canvas_path *p,
    mulib_box clip,const mulib_pattern *source,mulib_pd op,mulib_fill_rule rule)
{
    if (!s||!p||!source||p->count>1048576) return 0;
    clip=mulib_box_intersect(s->bounds,clip);
    if (!p->count||!mulib_box_nonempty(clip)) return 1;
    double top=clip.y1,bottom=clip.y0;
    for (size_t i=0;i<p->count;i++) {
        mulib_edge e=p->edges[i];
        top=fmin(top,fmin(e.a.y,e.b.y));
        bottom=fmax(bottom,fmax(e.a.y,e.b.y));
    }
    if (top>clip.y0) clip.y0=(int)floor(top);
    if (bottom<clip.y1) clip.y1=(int)ceil(bottom);
    if (!mulib_box_nonempty(clip)) return 1;
    mulib_crossing *cross=(mulib_crossing *)malloc(2*p->count*sizeof(*cross));
    uint8_t *row=(uint8_t *)malloc((size_t)(clip.x1-clip.x0));
    if (!cross||!row) { free(cross); free(row); return 0; }
    for (int y=clip.y0;y<clip.y1;y++) {
        mulib_scanline(p,rule,clip,y,cross,row);
        for (int x=clip.x0;x<clip.x1;x++)
            mulib_surface_blend(s,x,y,source,op,(uint8_t)((row[x-clip.x0]*255+8)/16));
    }
    free(cross);
    free(row);
    return 1;
}
#endif
