/** @file mulib-pattern.h
 * @brief Solid, two-stop linear and radial gradients and repeating images.
 * Static inline C11. See manual/canvas.md for contracts and limits.
 */
#ifndef MULIB_PATTERN_H
#define MULIB_PATTERN_H
#include "mulib-pixmap.h"
#include "mulib-affine.h"
typedef enum { MULIB_SOLID, MULIB_LINEAR, MULIB_RADIAL, MULIB_TILE } mulib_pattern_kind;
typedef struct {
    mulib_pattern_kind kind;
    uint32_t first,last;
    mulib_xy a,b;
    const mulib_pixmap *image;
} mulib_pattern;

static inline mulib_pattern mulib_solid(uint32_t color)
{
    mulib_pattern p={MULIB_SOLID,color,color,{0,0},{0,0},NULL};
    return p;
}

static inline uint32_t mulib_pattern_sample(const mulib_pattern *p,double x,double y)
{
    if (!p||!isfinite(x)||!isfinite(y)) return 0;
    if (p->kind==MULIB_SOLID) return p->first;
    if (p->kind==MULIB_TILE) {
        const mulib_pixmap *im=p->image;
        if (!im || im->width<=0 || im->height<=0) return 0;
        int i=(int)fmod(floor(x),im->width),j=(int)fmod(floor(y),im->height);
        return mulib_pixmap_get(im,i<0?i+im->width:i,j<0?j+im->height:j);
    }
    double dx=p->b.x-p->a.x,dy=p->b.y-p->a.y,len=hypot(dx,dy);
    if (!(len>0)) return p->last;
    x-=p->a.x; y-=p->a.y;
    double t=p->kind==MULIB_RADIAL ? hypot(x,y)/len : (x*dx+y*dy)/(len*len);
    return mulib_composite(MULIB_PD_SOURCE,p->last,p->first,
                           (uint8_t)(255*fmin(1,fmax(0,t))+0.5));
}
#endif
