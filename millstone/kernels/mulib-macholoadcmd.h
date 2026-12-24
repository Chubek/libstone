
/** @file mulib-macholoadcmd.h
 * @brief Read bounded Mach-O load command.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_MACHOLOADCMD_H
#define MULIB_MACHOLOADCMD_H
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

static inline int mulib_macholoadcmd_next(mulib_bincursor *c,int be,uint32_t *cmd,mulib_binview *v){if(!c||!cmd||!v)return 0;mulib_bincursor t=*c;uint64_t a,z;if(!mulib_bincursor_read(&t,4,be,&a)||!mulib_bincursor_read(&t,4,be,&z)||z<8||(z&3)||z-8>t.n-t.i)return 0;*cmd=(uint32_t)a;v->p=c->p+c->i;v->n=(size_t)z;t.i+=(size_t)z-8;*c=t;return 1;}
#ifdef __cplusplus
}
#endif
#endif
