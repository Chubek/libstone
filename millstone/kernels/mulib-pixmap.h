/** @file mulib-pixmap.h
 * @brief Checked strided native ARGB, XRGB and RGB565 pixel access.
 * Static inline C11. See manual/canvas.md for contracts and limits.
 */
#ifndef MULIB_PIXMAP_H
#define MULIB_PIXMAP_H
#include "mulib-composite.h"
#include "mulib-region.h"
#include <string.h>
typedef enum { MULIB_PIX_ARGB, MULIB_PIX_XRGB, MULIB_PIX_565 } mulib_pixfmt;
typedef struct {
    unsigned char *data;
    size_t stride;
    int width,height;
    mulib_pixfmt format;
} mulib_pixmap;

static inline int mulib_pixmap_init(mulib_pixmap *p,void *data,size_t bytes,
    int w,int h,size_t stride,mulib_pixfmt fmt)
{
    if (!p||!data||w<=0||h<=0||w>1000000||h>1000000||
        (unsigned)fmt>MULIB_PIX_565 || stride<(size_t)w*(fmt==MULIB_PIX_565?2:4)
        || (size_t)h>bytes/stride) return 0;
    mulib_pixmap v={(unsigned char *)data,stride,w,h,fmt};
    *p=v;
    return 1;
}

static inline uint32_t mulib_pixmap_get(const mulib_pixmap *p,int x,int y)
{
    if (!p||x<0||y<0||x>=p->width||y>=p->height) return 0;
    const unsigned char *row=p->data+y*p->stride;
    if (p->format==MULIB_PIX_565) {
        uint16_t u;
        memcpy(&u,row+2*x,2);
        return mulib_rgba8(((u>>11)*255+15)/31,(((u>>5)&63)*255+31)/63,
                           ((u&31)*255+15)/31,255);
    }
    uint32_t v;
    memcpy(&v,row+x*4,4);
    return p->format==MULIB_PIX_XRGB ? v|0xff000000u : v;
}

static inline void mulib_pixmap_put(mulib_pixmap *p,int x,int y,uint32_t v)
{
    if (!p||x<0||y<0||x>=p->width||y>=p->height) return;
    unsigned char *row=p->data+y*p->stride;
    if (p->format==MULIB_PIX_565) {
        uint16_t u=(uint16_t)(((v>>8)&0xf800)|((v>>5)&0x7e0)|((v>>3)&31));
        memcpy(row+x*2,&u,2);
    } else {
        if (p->format==MULIB_PIX_XRGB) v|=0xff000000u;
        memcpy(row+x*4,&v,4);
    }
}
#endif
