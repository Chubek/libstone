/** @file mulib-vcsblame.h
 * @brief Transfer line/token provenance through an edit script for one parent; compose across history.
 * Define MULIB_IMPL_VCSBLAME and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSBLAME_H
#define MULIB_VCSBLAME_H
#include "mulib-myers.h"
#include "mulib-vcsoid.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_vcsblame_transfer(const uint64_t *,size_t,const mulib_vcsoid_t *,const uint64_t *,size_t,const mulib_vcsoid_t *,size_t,mulib_vcsoid_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSBLAME) && !defined(MULIB_VCSBLAME_IMPLEMENTED)
#define MULIB_VCSBLAME_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
typedef struct {const mulib_vcsoid_t *parent,*current;mulib_vcsoid_t *out;} mulib_vcsblame_ctx_;
static int mulib_vcsblame_visit_(void *ctx,unsigned op,size_t a,size_t b){mulib_vcsblame_ctx_ *c=ctx;if(op==MULIB_MYERS_EQUAL)c->out[b]=c->parent[a];else if(op==MULIB_MYERS_INSERT)c->out[b]=*c->current;return 1;}
int mulib_vcsblame_transfer(const uint64_t *a,size_t n,const mulib_vcsoid_t *origin,const uint64_t *b,size_t m,const mulib_vcsoid_t *id,size_t budget,mulib_vcsoid_t *out){
    if((!origin&&n)||!id||(!out&&m)||m>SIZE_MAX/sizeof *out)return 0;
    mulib_vcsoid_t *tmp=malloc((m?m:1)*sizeof *tmp);if(!tmp)return 0;mulib_vcsblame_ctx_ c={origin,id,tmp};
    int ok=mulib_myers_diff(a,n,b,m,budget,mulib_vcsblame_visit_,&c);if(ok&&m)memcpy(out,tmp,m*sizeof *out);free(tmp);return ok;
}
#endif
