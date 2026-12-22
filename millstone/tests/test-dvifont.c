/* Standalone API contract test for mulib-dvifont. */
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_DVIFONT
#include "mulib-dvifont.h"
#include <assert.h>

static const unsigned char font[] = {
    0,21, 0,2, 0,251, 0,255, 0,5, 0,1, 0,1, 0,1, 0,0, 0,0, 0,0, 0,0,
    0x12,0x34,0x56,0x78, 0,0xa0,0,0,                 /* checksum, design size */
    1,0,0,0, 0,0,0,0, 2,0,0,0, 3,0,0,0, 4,0,0,0,    /* chars 251 to 255 */
    0,0,0,0, 0,8,0,1, 255,248,0,1, 0,0,0,0, 0,255,255,255,
    0,0,0,0, 0,0,0,0, 0,0,0,0                       /* height, depth, italic */
};

static void check_reads(void)
{
    const unsigned char bytes[] = {0,1,2,3,4,5};
    mulib_dvifont_view_t view;
    uint16_t u16;
    uint32_t u32;
    mulib_typecore_slice_t slice;
    assert(mulib_dvifont_open(&view, bytes, sizeof bytes));
    assert(mulib_dvifont_read_u16(&view, 0, &u16) && u16 == 1);
    assert(mulib_dvifont_read_u32(&view, 1, &u32) && u32 == 0x01020304);
    assert(!mulib_dvifont_slice(&view, 5, 2, &slice));
    assert(mulib_dvifont_open(&view, NULL, 0));
    assert(mulib_dvifont_slice(&view, 0, 0, &slice) && !slice.data && !slice.size);
}

static void check_advances(void)
{
    const mulib_typecore_slice_t bytes = {font, sizeof font};
    mulib_dvifont_tfm_t tfm;
    int32_t advance;
    assert(mulib_dvifont_tfm_load(bytes, 655360, &tfm));
    assert(tfm.checksum == UINT32_C(0x12345678));
    assert(mulib_dvifont_tfm_advance(&tfm, 251, &advance) && advance == 327680);
    assert(mulib_dvifont_tfm_advance(&tfm, 253, &advance) && advance == -327680);
    assert(mulib_dvifont_tfm_advance(&tfm, 254, &advance) && advance == 0);
    assert(mulib_dvifont_tfm_advance(&tfm, 255, &advance) && advance == 10485759);
    assert(!mulib_dvifont_tfm_advance(&tfm, 250, &advance) && advance == 10485759);
    assert(!mulib_dvifont_tfm_advance(&tfm, 252, &advance) && advance == 10485759);
    assert(!mulib_dvifont_tfm_advance(&tfm, 256, &advance) && advance == 10485759);

    assert(mulib_dvifont_tfm_load(bytes, 1, &tfm));
    assert(mulib_dvifont_tfm_advance(&tfm, 253, &advance) && advance == -1);
    assert(mulib_dvifont_tfm_load(bytes, 8388609, &tfm));
    assert(mulib_dvifont_tfm_advance(&tfm, 251, &advance) && advance == 4194312);
    assert(mulib_dvifont_tfm_advance(&tfm, 253, &advance) && advance == -4194296);
    assert(mulib_dvifont_tfm_load(bytes, (UINT32_C(1) << 27) - 1, &tfm));
    assert(mulib_dvifont_tfm_advance(&tfm, 255, &advance) && advance == 2147483264);
}

static void check_empty_font(void)
{
    const unsigned char empty[48] = {
        0,12, 0,2, 1,0, 0,255, 0,1, 0,1, 0,1, 0,1, 0,0, 0,0, 0,0, 0,0,
        0,0,0,0, 0,0xa0,0,0
    };
    const mulib_typecore_slice_t bytes = {empty, sizeof empty};
    mulib_dvifont_tfm_t tfm;
    int32_t advance = 1;
    assert(mulib_dvifont_tfm_load(bytes, 655360, &tfm));
    assert(tfm.checksum == 0);
    assert(!mulib_dvifont_tfm_advance(&tfm, 255, &advance) && advance == 1);
}

static void check_malformed(void)
{
    unsigned char copy[sizeof font + 1];
    memcpy(copy, font, sizeof font);
    copy[sizeof font] = 0xff;
    mulib_typecore_slice_t bytes = {copy, sizeof copy};
    mulib_dvifont_tfm_t tfm;
    assert(mulib_dvifont_tfm_load(bytes, 655360, &tfm)); /* trailing data */
    assert(!mulib_dvifont_tfm_load(bytes, 0, &tfm));
    assert(!mulib_dvifont_tfm_load(bytes, UINT32_C(1) << 27, &tfm));
    assert(!mulib_dvifont_tfm_load(bytes, 655360, NULL));
    for (size_t size = 0; size < sizeof font; ++size) {
        bytes.size = size;
        assert(!mulib_dvifont_tfm_load(bytes, 655360, &tfm));
    }

    bytes.size = sizeof font;
    copy[1] = 20; /* declared length disagrees with table sizes */
    assert(!mulib_dvifont_tfm_load(bytes, 655360, &tfm));
    copy[1] = font[1];
    copy[8] = 1; /* width count 261 */
    assert(!mulib_dvifont_tfm_load(bytes, 655360, &tfm));
    copy[8] = font[8];
    copy[48] = 5; /* last character indexes past the width table */
    assert(!mulib_dvifont_tfm_load(bytes, 655360, &tfm));
    copy[48] = font[48];
    copy[55] = 1; /* width zero must be zero */
    assert(!mulib_dvifont_tfm_load(bytes, 655360, &tfm));
    copy[55] = font[55];
    copy[56] = 1; /* invalid fix_word sign byte */
    assert(!mulib_dvifont_tfm_load(bytes, 655360, &tfm));
    assert(tfm.checksum == UINT32_C(0x12345678));
    int32_t advance;
    assert(mulib_dvifont_tfm_advance(&tfm, 255, &advance) && advance == 10485759);
}

int main(void)
{
    check_reads();
    check_advances();
    check_empty_font();
    check_malformed();
    return 0;
}
