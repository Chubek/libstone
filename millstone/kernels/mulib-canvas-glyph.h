/** @file mulib-canvas-glyph.h
 * @brief Cached alpha glyph masks from fontdraw and canvas compositing.
 * Static inline C11. See manual/canvas.md for contracts and limits.
 */
#ifndef MULIB_CANVAS_GLYPH_H
#define MULIB_CANVAS_GLYPH_H
#include "mulib-canvas.h"
#include "mulib-fontdraw.h"
typedef struct {
    uint64_t key;
    unsigned char *alpha;
    int width,height,left,top;
} mulib_canvas_glyph;

static inline void mulib_canvas_glyph_clear(mulib_canvas_glyph *g)
{
    free(g->alpha);
    g->alpha=NULL;
    g->width=g->height=0;
}

static inline int mulib_canvas_glyph_cache(mulib_canvas_glyph *g,uint64_t key,
    const mulib_fontdraw_bitmap_t *bitmap)
{
    if (!g) return 0;
    if (g->alpha&&key==g->key) return 1;
    unsigned char *alpha=NULL;
    if (!bitmap||bitmap->width>1000000||bitmap->height>1000000||
        mulib_fontdraw_alpha(bitmap,&alpha)!=0) return 0;
    mulib_canvas_glyph_clear(g);
    g->key=key; g->alpha=alpha;
    g->width=(int)bitmap->width; g->height=(int)bitmap->height;
    g->left=bitmap->left; g->top=bitmap->top;
    return 1;
}

static inline void mulib_canvas_show_glyph(mulib_canvas *c,const mulib_canvas_glyph *g,
                                           int x,int baseline)
{
    int64_t left=(int64_t)x+g->left,top=(int64_t)baseline-g->top;
    mulib_box b=mulib_box_intersect(c->state.clip,c->target->bounds);
    if (!g->alpha) return;
    for (int j=0;j<g->height;j++) {
        if (top+j<b.y0||top+j>=b.y1) continue;
        for (int i=0;i<g->width;i++) {
            if (left+i<b.x0||left+i>=b.x1) continue;
            mulib_surface_blend(c->target,(int)(left+i),(int)(top+j),
                &c->state.source,c->state.op,g->alpha[(size_t)j*g->width+i]);
        }
    }
}
#endif
