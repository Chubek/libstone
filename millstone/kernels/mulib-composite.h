/** @file mulib-composite.h
 * @brief Premultiplied ARGB8 Porter-Duff operations and coverage.
 * Static inline C11. See manual/canvas.md for contracts and limits.
 */
#ifndef MULIB_COMPOSITE_H
#define MULIB_COMPOSITE_H
#include <stdint.h>
typedef enum {
    MULIB_PD_OVER, MULIB_PD_SOURCE, MULIB_PD_CLEAR, MULIB_PD_IN, MULIB_PD_OUT,
    MULIB_PD_ATOP, MULIB_PD_XOR, MULIB_PD_ADD, MULIB_PD_DEST, MULIB_PD_DEST_OVER,
    MULIB_PD_DEST_IN, MULIB_PD_DEST_OUT, MULIB_PD_DEST_ATOP
} mulib_pd;

static inline uint32_t mulib_rgba8(uint8_t r,uint8_t g,uint8_t b,uint8_t a)
{
    return ((uint32_t)a<<24) | (((r*a+127u)/255)<<16) |
           (((g*a+127u)/255)<<8) | ((b*a+127u)/255);
}

static inline uint32_t mulib_composite(mulib_pd op,uint32_t s,uint32_t d,uint8_t mask)
{
    unsigned sa=s>>24,da=d>>24,fs=255,fd=255-sa;
    switch (op) {
    case MULIB_PD_OVER: break;
    case MULIB_PD_SOURCE: fd=0; break;
    case MULIB_PD_CLEAR: fs=fd=0; break;
    case MULIB_PD_IN: fs=da; fd=0; break;
    case MULIB_PD_OUT: fs=255-da; fd=0; break;
    case MULIB_PD_ATOP: fs=da; break;
    case MULIB_PD_XOR: fs=255-da; break;
    case MULIB_PD_ADD: fd=255; break;
    case MULIB_PD_DEST_OVER: fs=255-da; fd=255; break;
    case MULIB_PD_DEST_IN: fs=0; fd=sa; break;
    case MULIB_PD_DEST_OUT: fs=0; break;
    case MULIB_PD_DEST_ATOP: fs=255-da; fd=sa; break;
    default: return d;
    }
    uint32_t out=0;
    for (unsigned k=0;k<32;k+=8) {
        unsigned a=(s>>k)&255,b=(d>>k)&255,v=(a*fs+b*fd+127)/255;
        if (v>255) v=255;
        out|=(uint32_t)((v*mask+b*(255-mask)+127)/255)<<k;
    }
    return out;
}
#endif
