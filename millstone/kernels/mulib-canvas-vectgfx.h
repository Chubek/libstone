/** @file mulib-canvas-vectgfx.h
 * @brief Append existing vectgfx geometry through the current canvas transform.
 * Static inline C11. See manual/canvas.md for contracts and limits.
 */
#ifndef MULIB_CANVAS_VECTGFX_H
#define MULIB_CANVAS_VECTGFX_H
#include "mulib-canvas.h"
#include "mulib-vectgfx.h"
static inline int mulib_canvas_append(mulib_canvas *c,const mulib_vectgfx_t *path)
{
    if (!c||!path) return 0;
    mulib_canvas_path old=c->path;
    mulib_vectgfx_command_t cmd;
    for (size_t i=0;mulib_vectgfx_command_at(path,i,&cmd);i++) {
        mulib_linalg_vec2_t *v=cmd.p;
        double x=v[2].x,y=v[2].y;
        int ok=0;
        switch (cmd.kind) {
        case 'M': ok=mulib_canvas_move(c,x,y); break;
        case 'L': ok=mulib_canvas_line(c,x,y); break;
        case 'Z': ok=mulib_canvas_close(c); break;
        case 'C': ok=mulib_canvas_cubic(c,v[0].x,v[0].y,v[1].x,v[1].y,x,y); break;
        case 'Q': {
            mulib_xy a=c->path.current,b=mulib_canvas_point(c,v[0].x,v[0].y);
            mulib_xy d=mulib_canvas_point(c,x,y);
            mulib_xy u={(a.x+2*b.x)/3,(a.y+2*b.y)/3};
            mulib_xy w={(d.x+2*b.x)/3,(d.y+2*b.y)/3};
            ok=mulib_path_curve(&c->path,u,w,d,c->state.tolerance);
            break;
        }
        }
        if (!ok) { c->path=old; return 0; }
    }
    return 1;
}
#endif
