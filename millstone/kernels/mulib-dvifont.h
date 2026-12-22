/** @file mulib-dvifont.h
 * @brief Bounds-checked DVI font data access and TeX font metric advances.
 * ISO C11, no third-party libraries. Define MULIB_IMPL_DVIFONT once.
 * Public implementation depends on mulib-typecore.h (MULIB_IMPL_TYPECORE).
 * See manual/mulib-dvifont.md for scope and limitations.
 */
#ifndef MULIB_DVIFONT_H
#define MULIB_DVIFONT_H
#include "mulib-typecore.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_dvifont_view { mulib_typecore_slice_t bytes; } mulib_dvifont_view_t;
int mulib_dvifont_open(mulib_dvifont_view_t *v, const void *bytes, size_t size);
int mulib_dvifont_read_u16(const mulib_dvifont_view_t *v, size_t offset, uint16_t *value);
int mulib_dvifont_read_u32(const mulib_dvifont_view_t *v, size_t offset, uint32_t *value);
int mulib_dvifont_slice(const mulib_dvifont_view_t *v, size_t offset, size_t length, mulib_typecore_slice_t *out);

typedef struct mulib_dvifont_tfm {
    uint32_t checksum;
    int32_t advance[256];
    uint8_t present[256];
} mulib_dvifont_tfm_t;

/** Read the TFM width tables at the DVI font's scale (0 < scale < 2^27).
 * The result owns its data and is unchanged on failure. */
int mulib_dvifont_tfm_load(mulib_typecore_slice_t tfm, uint32_t scale,
                          mulib_dvifont_tfm_t *out);
/** Read a present glyph's signed advance in DVI units. On failure, leave it unchanged. */
int mulib_dvifont_tfm_advance(const mulib_dvifont_tfm_t *tfm, uint32_t code,
                             int32_t *out);
#ifdef __cplusplus
}
#endif
#endif /* MULIB_DVIFONT_H */
#if defined(MULIB_IMPL_DVIFONT) && !defined(MULIB_DVIFONT_H_IMPLEMENTED)
#define MULIB_DVIFONT_H_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
int mulib_dvifont_open(mulib_dvifont_view_t *v, const void *bytes, size_t n)
{
    if (!v || (!bytes && n)) return 0;
    v->bytes.data = (const unsigned char *)bytes;
    v->bytes.size = n;
    return 1;
}
int mulib_dvifont_read_u16(const mulib_dvifont_view_t *v,size_t i,uint16_t *o){return v&&mulib_typecore_read16be(v->bytes,i,o);}
int mulib_dvifont_read_u32(const mulib_dvifont_view_t *v,size_t i,uint32_t *o){return v&&mulib_typecore_read32be(v->bytes,i,o);}
int mulib_dvifont_slice(const mulib_dvifont_view_t *v, size_t at, size_t len,
                       mulib_typecore_slice_t *o)
{
    if (!v || !o || at > v->bytes.size || len > v->bytes.size - at)
        return 0;
    o->data = at ? v->bytes.data + at : v->bytes.data;
    o->size = len;
    return 1;
}

int mulib_dvifont_tfm_load(mulib_typecore_slice_t tfm, uint32_t scale,
                          mulib_dvifont_tfm_t *out)
{
    uint16_t fields[12];
    if (!out || !tfm.data || tfm.size < 24 || !scale || scale >= (UINT32_C(1) << 27))
        return 0;
    for (size_t i = 0; i < 12; ++i)
        mulib_typecore_read16be(tfm, i * 2, &fields[i]);
    const unsigned words = fields[0], header_words = fields[1];
    const unsigned first = fields[2], last = fields[3], width_count = fields[4];
    if (words > 32767 || header_words < 2 || last > 255 || first > last + 1 ||
        !width_count || width_count > 256)
        return 0;
    const unsigned characters = last + 1 - first;
    uint32_t total_words = 6 + header_words + characters;
    for (size_t i = 4; i < 12; ++i)
        total_words += fields[i];
    if (words != total_words || words > tfm.size / 4)
        return 0;

    const unsigned char *info = tfm.data + 4 * (6 + header_words);
    const unsigned char *width = info + 4 * characters;
    if (width[0] || width[1] || width[2] || width[3])
        return 0;

    /* TeX's staged fix_word scaling, including reduction for large fonts.
     * Dividing a signed product once would change rounding for some widths. */
    int64_t z = scale;
    int64_t alpha = 16;
    while (z >= 8388608) {
        z /= 2;
        alpha *= 2;
    }
    const int64_t beta = 256 / alpha;
    const int64_t negative_offset = alpha * z;
    int32_t scaled[256];
    for (unsigned i = 0; i < width_count; ++i, width += 4) {
        if (width[0] != 0 && width[0] != 255)
            return 0;
        int64_t advance = (((width[3] * z / 256 + width[2] * z) / 256) +
                           width[1] * z) / beta;
        if (width[0] == 255)
            advance -= negative_offset;
        scaled[i] = (int32_t)advance;
    }

    mulib_dvifont_tfm_t metrics = {0, {0}, {0}};
    mulib_typecore_read32be(tfm, 24, &metrics.checksum);
    for (unsigned i = 0; i < characters; ++i) {
        const unsigned index = info[4 * i];
        if (index >= width_count)
            return 0;
        metrics.present[first + i] = index != 0;
        metrics.advance[first + i] = scaled[index];
    }
    *out = metrics;
    return 1;
}

int mulib_dvifont_tfm_advance(const mulib_dvifont_tfm_t *tfm, uint32_t code,
                             int32_t *out)
{
    if (!tfm || !out || code >= 256 || !tfm->present[code])
        return 0;
    *out = tfm->advance[code];
    return 1;
}
#ifdef __cplusplus
}
#endif
#endif
