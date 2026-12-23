/** @file mulib-histogramdiff.h
 * @brief Low-frequency anchored histogram-style diff with bounded Myers gaps.
 * Define MULIB_IMPL_HISTOGRAMDIFF and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_HISTOGRAMDIFF_H
#define MULIB_HISTOGRAMDIFF_H
#include "mulib-myers.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_histogramdiff(const uint64_t *,size_t,const uint64_t *,size_t,size_t,mulib_myers_visit_fn,void *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_HISTOGRAMDIFF) && !defined(MULIB_HISTOGRAMDIFF_IMPLEMENTED)
#define MULIB_HISTOGRAMDIFF_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-anchor.h"
int mulib_histogramdiff(const uint64_t *a,size_t n,const uint64_t *b,size_t m,size_t budget,mulib_myers_visit_fn visit,void *ctx){return mv_anchor_diff(a,n,b,m,budget,64,visit,ctx);}
#endif
