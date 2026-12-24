#include "kernel_internal.h"
#include <string.h>

static uint32_t rotate_left(uint32_t value, unsigned count)
{
    return (value << count) | (value >> (32 - count));
}

static void sha1_block(uint32_t state[5], const unsigned char block[64])
{
    uint32_t words[80];
    for (unsigned i = 0; i < 16; ++i) {
        const unsigned char *p = block + i * 4;
        words[i] = (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
                   (uint32_t)p[2] << 8 | (uint32_t)p[3];
    }
    for (unsigned i = 16; i < 80; ++i)
        words[i] = rotate_left(words[i - 3] ^ words[i - 8] ^
                               words[i - 14] ^ words[i - 16], 1);

    uint32_t a = state[0], b = state[1], c = state[2], d = state[3], e = state[4];
    for (unsigned i = 0; i < 80; ++i) {
        uint32_t f, constant;
        if (i < 20) {
            f = (b & c) | (~b & d);
            constant = UINT32_C(0x5a827999);
        } else if (i < 40) {
            f = b ^ c ^ d;
            constant = UINT32_C(0x6ed9eba1);
        } else if (i < 60) {
            f = (b & c) | (b & d) | (c & d);
            constant = UINT32_C(0x8f1bbcdc);
        } else {
            f = b ^ c ^ d;
            constant = UINT32_C(0xca62c1d6);
        }
        uint32_t next = rotate_left(a, 5) + f + e + constant + words[i];
        e = d;
        d = c;
        c = rotate_left(b, 30);
        b = a;
        a = next;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
}

/* Hash the final ELF bytes with the build ID descriptor cleared. The
 * resulting 20 bytes are an image identifier, not a signature. */
void oc_kernel_build_id(unsigned char *image, size_t size, size_t descriptor)
{
    uint32_t state[] = {
        UINT32_C(0x67452301), UINT32_C(0xefcdab89), UINT32_C(0x98badcfe),
        UINT32_C(0x10325476), UINT32_C(0xc3d2e1f0)
    };
    unsigned char tail[128] = {0};
    memset(image + descriptor, 0, 20);
    size_t complete = size & ~(size_t)63;
    for (size_t i = 0; i < complete; i += 64)
        sha1_block(state, image + i);
    size_t remainder = size - complete;
    memcpy(tail, image + complete, remainder);
    tail[remainder] = 0x80;
    size_t end = remainder < 56 ? 64 : 128;
    uint64_t bits = (uint64_t)size * 8;
    for (unsigned i = 0; i < 8; ++i)
        tail[end - i - 1] = (unsigned char)(bits >> (i * 8));
    sha1_block(state, tail);
    if (end == 128)
        sha1_block(state, tail + 64);
    for (unsigned i = 0; i < 20; ++i)
        image[descriptor + i] = (unsigned char)(state[i / 4] >> (24 - 8 * (i % 4)));
}
