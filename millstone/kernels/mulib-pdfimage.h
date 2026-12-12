/** @file mulib-pdfimage.h
 * @brief Raw 8-bit image XObject emission and binary inspection.
 * ISO C11, no third-party libraries. Define MULIB_IMPL_PDFIMAGE once.
 * Public implementation depends on mulib-typecore.h (MULIB_IMPL_TYPECORE).
 * See manual/mulib-pdfimage.md for scope and limitations.
 */
#ifndef MULIB_PDFIMAGE_H
#define MULIB_PDFIMAGE_H
#include "mulib-typecore.h"
#include <math.h>
#include <ctype.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_pdfimage_view { mulib_typecore_slice_t bytes; } mulib_pdfimage_view_t;
int mulib_pdfimage_open(mulib_pdfimage_view_t *v, const void *bytes, size_t size);
int mulib_pdfimage_read_u16(const mulib_pdfimage_view_t *v, size_t offset, uint16_t *value);
int mulib_pdfimage_read_u32(const mulib_pdfimage_view_t *v, size_t offset, uint32_t *value);
int mulib_pdfimage_slice(const mulib_pdfimage_view_t *v, size_t offset, size_t length, mulib_typecore_slice_t *out);
int mulib_pdfimage_xobject(const mulib_pdfimage_view_t *v, size_t width, size_t height,
                           unsigned channels, mulib_typecore_buf_t *out);
#ifdef __cplusplus
}
#endif
#endif /* MULIB_PDFIMAGE_H */
#if defined(MULIB_IMPL_PDFIMAGE) && !defined(MULIB_PDFIMAGE_H_IMPLEMENTED)
#define MULIB_PDFIMAGE_H_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
int mulib_pdfimage_open(mulib_pdfimage_view_t *v,const void *bytes,size_t n){if(!v||(!bytes&&n))return 0;v->bytes=(mulib_typecore_slice_t){(const unsigned char*)bytes,n};return 1;}
int mulib_pdfimage_read_u16(const mulib_pdfimage_view_t *v,size_t i,uint16_t *o){return v&&mulib_typecore_read16be(v->bytes,i,o);}
int mulib_pdfimage_read_u32(const mulib_pdfimage_view_t *v,size_t i,uint32_t *o){return v&&mulib_typecore_read32be(v->bytes,i,o);}
int mulib_pdfimage_slice(const mulib_pdfimage_view_t *v,size_t at,size_t len,mulib_typecore_slice_t *o){if(!v||!o||at>v->bytes.size||len>v->bytes.size-at)return 0;*o=(mulib_typecore_slice_t){at ? v->bytes.data+at : v->bytes.data,len};return 1;}

#include "detail/mulib-pdfemit.h"

int mulib_pdfimage_xobject(const mulib_pdfimage_view_t *v, size_t width, size_t height,
                           unsigned channels, mulib_typecore_buf_t *out)
{
    const char *space = channels == 1 ? "Gray" : channels == 3 ? "RGB" :
                        channels == 4 ? "CMYK" : NULL;
    if (!space || !out || !v || !v->bytes.data || !width || !height ||
        width > INT_MAX || height > INT_MAX || width > SIZE_MAX / channels / height ||
        width * height * channels != v->bytes.size) return 0;
    mulib_typecore_buf_t b = {0};
    int ok = mulib_pdfemit_fmt(&b, "<< /Type /XObject /Subtype /Image /Width %zu /Height %zu "
                              "/ColorSpace /Device%s /BitsPerComponent 8 /Length %zu >>\nstream\n",
                              width, height, space, v->bytes.size) &&
             mulib_typecore_append(&b, v->bytes.data, v->bytes.size) &&
             mulib_typecore_text(&b, "\nendstream");
    return mulib_pdfemit_finish(out, &b, ok);
}
#ifdef __cplusplus
}
#endif
#endif
