/* Check axis-aligned box placement bounds and overlap.
 * Define MULIB_IMPL_CUBEPACK in exactly one C translation unit.
 * See manual/mulib-cubepack.md for scope and ownership.
 */
#ifndef MULIB_CUBEPACK_H
#define MULIB_CUBEPACK_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint32_t x,y,z,w,h,d;} mulib_cubepack_box;
int mulib_cubepack_fits(const mulib_cubepack_box *placed,size_t n,mulib_cubepack_box b,uint32_t w,uint32_t h,uint32_t d);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_CUBEPACK) && !defined(MULIB_CUBEPACK_IMPLEMENTED)
#define MULIB_CUBEPACK_IMPLEMENTED
int mulib_cubepack_fits(const mulib_cubepack_box *placed,size_t n,mulib_cubepack_box b,uint32_t w,uint32_t h,uint32_t d){
    if((n&&!placed)||!b.w||!b.h||!b.d||b.x>w||b.w>w-b.x||b.y>h||b.h>h-b.y||b.z>d||b.d>d-b.z)return 0;
    for(size_t i=0;i<n;i++){
        mulib_cubepack_box a=placed[i];
        if(!a.w||!a.h||!a.d||a.x>w||a.w>w-a.x||a.y>h||a.h>h-a.y||a.z>d||a.d>d-a.z)return 0;
        if(b.x<a.x+a.w&&a.x<b.x+b.w&&b.y<a.y+a.h&&a.y<b.y+b.h&&b.z<a.z+a.d&&a.z<b.z+b.d)return 0;
    }
    return 1;
}
#endif
