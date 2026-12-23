/** @file mulib-zlib.h
 * @brief RFC 1950 zlib framing (no preset dictionaries), bounded prefix and exact decoding.
 * Define MULIB_IMPL_ZLIB and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_ZLIB_H
#define MULIB_ZLIB_H
#include "mulib-deflate.h"
#include "mulib-adler32.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_zlib_encode(const void *, size_t, mulib_buffer_t *);
int mulib_zlib_decode_prefix(const void *,size_t,size_t,size_t *,mulib_buffer_t *);
int mulib_zlib_decode(const void *,size_t,size_t,mulib_buffer_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_ZLIB) && !defined(MULIB_ZLIB_IMPLEMENTED)
#define MULIB_ZLIB_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_zlib_encode(const void *p,size_t n,mulib_buffer_t *out) {
    if(!out||(!p&&n))return 0;
    mulib_buffer_t b={0}; unsigned char hdr[]={0x78,0x01};
    int ok=mulib_buffer_append(&b,hdr,2) && mulib_deflate_encode(p,n,&b)==MULIB_DEFLATE_OK &&
        mv_put32(&b,mulib_adler32(p,n));
    return mv_finish(out,&b,ok);
}
int mulib_zlib_decode_prefix(const void *data,size_t n,size_t max,size_t *used,mulib_buffer_t *out) {
    const unsigned char *p=data; size_t z=0; mulib_buffer_t b={0};
    if(!p||n<6||!used||!out||(p[0]&15)!=8||(p[0]>>4)>7||((unsigned)p[0]*256+p[1])%31||(p[1]&32))return 0;
    int ok=mulib_deflate_decode_prefix(p+2,n-6,max,&z,&b)==MULIB_DEFLATE_OK &&
        z<=n-6 && mv_be32(p+2+z)==mulib_adler32(b.data,b.length);
    ok=mv_finish(out,&b,ok); if(ok)*used=z+6;return ok;
}
int mulib_zlib_decode(const void *p,size_t n,size_t max,mulib_buffer_t *out) {
    mulib_buffer_t b={0};size_t used=0;
    int ok=mulib_zlib_decode_prefix(p,n,max,&used,&b)&&used==n;
    return mv_finish(out,&b,ok);
}
#endif
