#define MULIB_IMPL_DYNLOAD
#define MULIB_IMPL_FONTDRAW
#define MULIB_IMPL_VEC
#define MULIB_IMPL_LINALG
#define MULIB_IMPL_DRM
#define MULIB_IMPL_GLX
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_VECTGFX
#include "mulib-canvas-vectgfx.h"
#include "mulib-canvas-glyph.h"
#include "mulib-tess.h"
#include <assert.h>
#include <stdio.h>

static void geometry(void)
{
    mulib_affine m={2,0,1,3,7,-4},inv;
    mulib_xy v={2,3},w;
    assert(mulib_affine_inverse(m,&inv));
    w=mulib_map_xy(inv,mulib_map_xy(m,v));
    assert(hypot(w.x-v.x,w.y-v.y)<1e-10);
    m.a=0;
    assert(!mulib_affine_inverse(m,&inv));
    mulib_box b={0,0,8,8},hole={2,2,6,6},pieces[4];
    int area=0;
    assert(mulib_region_subtract(b,hole,pieces)==4);
    for (int i=0;i<4;i++) {
        mulib_box a=pieces[i];
        area+=(a.x1-a.x0)*(a.y1-a.y0);
        for (int j=0;j<i;j++)
            assert(!mulib_box_nonempty(mulib_box_intersect(a,pieces[j])));
    }
    assert(area==48);
    mulib_xy a={-4,2},z={12,2};
    assert(mulib_clip_line(b,&a,&z)&&a.x==0&&z.x==8);
    mulib_xy poly[]={{0,0},{4,0},{4,4},{2,2},{0,4}};
    mulib_triangle t[3];
    size_t idx[5];
    assert(!mulib_tessellate(poly,5,idx,t,2));
    assert(mulib_tessellate(poly,5,idx,t,3));
    double sum=0;
    for (int i=0;i<3;i++) sum+=mulib_turn_(t[i].a,t[i].b,t[i].c);
    assert(sum==24);
}

static void pixels(void)
{
    assert(mulib_composite(MULIB_PD_OVER,mulib_rgba8(255,0,0,128),
                           0xff0000ff,255)==0xff80007f);
    assert(mulib_composite(MULIB_PD_CLEAR,0,0xffffffff,128)==0x7f7f7f7f);
    for (int op=0;op<=MULIB_PD_DEST_ATOP;op++)
        assert(mulib_composite((mulib_pd)op,0x80102030,0x40404040,0)==0x40404040);
    unsigned char data[5]={0};
    mulib_pixmap map;
    assert(!mulib_pixmap_init(&map,data,3,2,1,4,MULIB_PIX_565));
    assert(mulib_pixmap_init(&map,data+1,4,2,1,4,MULIB_PIX_565));
    mulib_pixmap_put(&map,1,0,0xffff0000);
    mulib_pattern tile={MULIB_TILE,0,0,{0,0},{0,0},&map};
    assert(mulib_pattern_sample(&tile,-1,0)==0xffff0000);
    mulib_pattern g={MULIB_LINEAR,0xff000000,0xffffffff,{0,0},{4,0},NULL};
    assert(mulib_pattern_sample(&g,2,5)==0xff808080);
    g.kind=MULIB_RADIAL;
    assert(mulib_pattern_sample(&g,0,4)==0xffffffff);
}

int main(void)
{
    geometry();
    pixels();
    unsigned char data[36*8];
    memset(data,0,sizeof data);
    mulib_drm_dumb_t d=MULIB_DRM_DUMB_INIT;
    d.width=d.height=8; d.bpp=32; d.pitch=36; d.data=data; d.size=sizeof data;
    mulib_surface s;
    assert(!mulib_surface_drm(&s,&d,MULIB_PIX_XRGB));
    d.mapped_size=sizeof data;
    assert(mulib_surface_drm(&s,&d,MULIB_PIX_XRGB));
    mulib_canvas c;
    mulib_edge edges[256],scratch[1024];
    assert(mulib_canvas_init(&c,&s,edges,256));
    assert(!mulib_canvas_restore(&c));
    assert(!mulib_canvas_line(&c,1,1));
    assert(!mulib_canvas_rect(&c,0,0,NAN,4)&&!c.path.count);
    assert(mulib_canvas_save(&c));
    mulib_canvas_translate(&c,1,1);
    assert(mulib_canvas_rect(&c,0,0,6,6));
    assert(mulib_canvas_rect(&c,2,2,2,2));
    assert(mulib_canvas_restore(&c));
    c.state.source=mulib_solid(0xffffffff);
    c.state.rule=MULIB_EVEN_ODD;
    assert(mulib_canvas_fill(&c,1));
    assert(mulib_pixmap_get(&s.pixels,1,1)==0xffffffff);
    assert(mulib_pixmap_get(&s.pixels,3,3)==0xff000000);
    c.state.rule=MULIB_NONZERO;
    assert(mulib_canvas_fill(&c,0)&&!c.path.count);
    assert(mulib_pixmap_get(&s.pixels,3,3)==0xffffffff);
    assert(mulib_canvas_rect(&c,0,0,0.5,1));
    assert(mulib_canvas_fill(&c,0));
    assert(mulib_pixmap_get(&s.pixels,0,0)==0xff808080);
    assert(mulib_canvas_move(&c,0,4.5)&&mulib_canvas_line(&c,8,4.5));
    c.state.pen.on=c.state.pen.off=2;
    c.state.source=mulib_solid(0xffff0000);
    assert(!mulib_canvas_stroke(&c,scratch,1,0)&&c.path.count==1);
    assert(mulib_canvas_stroke(&c,scratch,1024,0));
    assert(mulib_pixmap_get(&s.pixels,1,4)==0xffff0000);
    assert(mulib_pixmap_get(&s.pixels,3,4)==0xffffffff);
    for (int i=0;i<3;i++) {
        c.state.pen.on=c.state.pen.off=0;
        c.state.pen.cap=(mulib_cap)i;
        c.state.pen.join=(mulib_join)i;
        assert(mulib_canvas_move(&c,1,1)&&mulib_canvas_line(&c,4,1));
        assert(mulib_canvas_line(&c,4,5));
        assert(mulib_canvas_stroke(&c,scratch,1024,0));
    }
    assert(mulib_canvas_move(&c,1,1)&&mulib_canvas_line(&c,4,1));
    assert(mulib_canvas_line(&c,1,1)&&mulib_canvas_close(&c));
    assert(c.path.count==2&&c.path.edges[1].close);
    mulib_path_reset_edges(&c.path);
    const char str[]="M 0 0 Q 3 6 6 0 C 6 1 4 2 3 4 Z";
    mulib_vectgfx_t *path=mulib_vectgfx_parse(str,sizeof str-1,NULL);
    assert(path&&mulib_canvas_append(&c,path)&&c.path.count>3);
    mulib_vectgfx_destroy(path);
    c.state.pen.on=c.state.pen.off=0;
    c.state.pen.join=MULIB_JOIN_ROUND;
    assert(mulib_canvas_stroke(&c,scratch,1024,0));
    unsigned char mask[]={255,0};
    mulib_fontdraw_bitmap_t bm={mask,2,1,2,2,256,0,1,0,0};
    mulib_canvas_glyph g={0};
    assert(mulib_canvas_glyph_cache(&g,1,&bm));
    mask[0]=0;
    assert(mulib_canvas_glyph_cache(&g,1,NULL));
    mulib_box clip={0,7,1,8};
    mulib_canvas_clip(&c,clip);
    mulib_canvas_show_glyph(&c,&g,0,8);
    assert(mulib_pixmap_get(&s.pixels,0,7)==0xffff0000);
    assert(mulib_pixmap_get(&s.pixels,1,7)==0xff000000);
    mulib_canvas_glyph_clear(&g);
    for (size_t y=0;y<8;y++) for (size_t i=32;i<36;i++) assert(!data[y*36+i]);
    puts("canvas OK");
    return 0;
}
