/* Write a headless PPM to stdout. */
#include "mulib-canvas.h"
#include <stdio.h>

int main(void)
{
    static uint32_t pixels[240][320];
    static mulib_edge edges[256],scratch[4096];
    mulib_surface s;
    mulib_canvas c;
    if (!mulib_surface_init(&s,pixels,sizeof pixels,320,240,sizeof pixels[0],
                            MULIB_PIX_XRGB)||!mulib_canvas_init(&c,&s,edges,256))
        return 1;
    mulib_pattern bg={MULIB_LINEAR,0xff102134,0xff224962,{0,0},{320,240},NULL};
    c.state.source=bg;
    mulib_canvas_paint(&c);
    mulib_canvas_translate(&c,160,120);
    mulib_canvas_rotate(&c,-0.28);
    if (!mulib_canvas_move(&c,-112,0)||
        !mulib_canvas_cubic(&c,-60,-100,60,-100,112,0)||
        !mulib_canvas_cubic(&c,60,100,-60,100,-112,0)||
        !mulib_canvas_close(&c)) return 1;
    mulib_pattern p={MULIB_RADIAL,0xff102134,0xff47d6c1,{160,120},{240,120},NULL};
    c.state.source=p;
    if (!mulib_canvas_fill(&c,1)) return 1;
    c.state.pen.width=3;
    c.state.pen.join=MULIB_JOIN_ROUND;
    c.state.source=mulib_solid(0xffffe8b0);
    if (!mulib_canvas_stroke(&c,scratch,4096,0)) return 1;
    printf("P6\n320 240\n255\n");
    for (int y=0;y<240;y++) for (int x=0;x<320;x++)
        for (int k=16;k>=0;k-=8) putchar((pixels[y][x]>>k)&255);
    return fflush(stdout)!=0||ferror(stdout);
}
