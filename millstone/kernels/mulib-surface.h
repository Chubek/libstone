/** @file mulib-surface.h
 * @brief Borrowed pixel targets and mapped DRM dumb buffer adapters.
 * Static inline C11. See manual/canvas.md for contracts and limits.
 */
#ifndef MULIB_SURFACE_H
#define MULIB_SURFACE_H
#include "mulib-pattern.h"
#include "mulib-drm.h"
typedef struct { mulib_pixmap pixels; mulib_box bounds; } mulib_surface;

static inline int mulib_surface_init(mulib_surface *s,void *data,size_t bytes,
    int width,int height,size_t pitch,mulib_pixfmt format)
{
    if (!s||!mulib_pixmap_init(&s->pixels,data,bytes,width,height,pitch,format))
        return 0;
    mulib_box b={0,0,width,height};
    s->bounds=b;
    return 1;
}

static inline int mulib_surface_drm(mulib_surface *s,const mulib_drm_dumb_t *d,
                                     mulib_pixfmt format)
{
    if (!d || d->mapped_size>d->size || d->width>1000000 || d->height>1000000 ||
        d->bpp!=(format==MULIB_PIX_565?16u:32u)) return 0;
    return mulib_surface_init(s,d->data,d->mapped_size,(int)d->width,
                              (int)d->height,d->pitch,format);
}

static inline void mulib_surface_blend(mulib_surface *s,int x,int y,
    const mulib_pattern *p,mulib_pd op,uint8_t coverage)
{
    if (!coverage||!s) return;
    uint32_t src=mulib_pattern_sample(p,x+0.5,y+0.5);
    uint32_t dst=mulib_pixmap_get(&s->pixels,x,y);
    mulib_pixmap_put(&s->pixels,x,y,mulib_composite(op,src,dst,coverage));
}
#endif
