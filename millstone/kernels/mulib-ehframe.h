
/** @file mulib-ehframe.h
 * @brief Read .eh_frame CIE/FDE record envelope (DWARF32).
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_EHFRAME_H
#define MULIB_EHFRAME_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-bincursor.h"
#include "mulib-binview.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_ehframe_record(mulib_bincursor *c,int be,int *cie,mulib_binview *body){if(!c||!cie||!body)return 0;mulib_bincursor t=*c;uint64_t z,id;if(!mulib_bincursor_read(&t,4,be,&z))return 0;if(!z){*cie=-1;body->p=t.p+t.i;body->n=0;*c=t;return 1;}if(z<4||z>=0xfffffff0u||z>t.n-t.i||!mulib_bincursor_read(&t,4,be,&id))return 0;*cie=id==0;body->p=t.p+t.i;body->n=(size_t)z-4;t.i+=body->n;*c=t;return 1;}
#ifdef __cplusplus
}
#endif
#endif
