#ifndef MULIB_SCRAPE_PROVENANCE_H
#define MULIB_SCRAPE_PROVENANCE_H
#include "detail/mulib-scrape-kit.h"
typedef struct {
  size_t offset, length;
  unsigned char document[32], span[32], lineage[32];
} mulib_scrape_provenance;
#ifdef __cplusplus
extern "C" {
int mulib_scrape_sha256(msk_view, unsigned char out[32]);
int mulib_scrape_provenance_make(msk_view, size_t, size_t, msk_view, msk_view,
                                 const unsigned char parent[32],
                                 mulib_scrape_provenance *);
int mulib_scrape_provenance_verify(msk_view, msk_view, msk_view,
                                   const unsigned char parent[32],
                                   const mulib_scrape_provenance *);
}
#else
/* Define in one C translation unit to export symbols for C++ callers. */
#ifdef MULIB_SCRAPE_PROVENANCE_EXTERN
#define MSK_PROVENANCE_API
#else
#define MSK_PROVENANCE_API static inline
#endif
/* SHA-256 (FIPS 180-4) one-shot, with streaming compression internally. */
static inline uint32_t msk_rotr(uint32_t x, unsigned n) {
  return (x >> n) | (x << (32 - n));
}
static inline void msk_sha_block(uint32_t h[8], const unsigned char p[64]) {
  static const uint32_t k[64] = {
      0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
      0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
      0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
      0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
      0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
      0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
      0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
      0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
      0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
      0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
      0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
  uint32_t w[64];
  for (unsigned i = 0; i < 16; i++)
    w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) |
           ((uint32_t)p[4 * i + 2] << 8) | p[4 * i + 3];
  for (unsigned i = 16; i < 64; i++) {
    uint32_t a = w[i - 15], b = w[i - 2];
    w[i] = w[i - 16] + (msk_rotr(a, 7) ^ msk_rotr(a, 18) ^ (a >> 3)) +
           w[i - 7] + (msk_rotr(b, 17) ^ msk_rotr(b, 19) ^ (b >> 10));
  }
  uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6],
           x = h[7];
  for (unsigned i = 0; i < 64; i++) {
    uint32_t t = x + (msk_rotr(e, 6) ^ msk_rotr(e, 11) ^ msk_rotr(e, 25)) +
                 ((e & f) ^ (~e & g)) + k[i] + w[i],
             u = (msk_rotr(a, 2) ^ msk_rotr(a, 13) ^ msk_rotr(a, 22)) +
                 ((a & b) ^ (a & c) ^ (b & c));
    x = g;
    g = f;
    f = e;
    e = d + t;
    d = c;
    c = b;
    b = a;
    a = t + u;
  }
  h[0] += a;
  h[1] += b;
  h[2] += c;
  h[3] += d;
  h[4] += e;
  h[5] += f;
  h[6] += g;
  h[7] += x;
}
/* Internal streaming state avoids allocating a concatenated lineage message. */
typedef struct {
  uint32_t h[8];
  unsigned char block[64];
  size_t used;
  uint64_t bytes;
} msk_sha256_state;
static inline void msk_sha256_init(msk_sha256_state *s) {
  static const uint32_t initial[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372,
                                      0xa54ff53a, 0x510e527f, 0x9b05688c,
                                      0x1f83d9ab, 0x5be0cd19};
  memcpy(s->h, initial, sizeof initial);
  s->used = 0;
  s->bytes = 0;
}
static inline int msk_sha256_update(msk_sha256_state *s, const void *data,
                                    size_t n) {
  const unsigned char *p = (const unsigned char *)data;
  if ((!p && n) || n > UINT64_MAX / 8 - s->bytes)
    return 0;
  s->bytes += (uint64_t)n;
  if (s->used) {
    size_t take = 64 - s->used;
    if (take > n)
      take = n;
    if (take)
      memcpy(s->block + s->used, p, take);
    s->used += take;
    if (take)
      p += take;
    n -= take;
    if (s->used == 64) {
      msk_sha_block(s->h, s->block);
      s->used = 0;
    }
  }
  while (n >= 64) {
    msk_sha_block(s->h, p);
    p += 64;
    n -= 64;
  }
  if (n) {
    memcpy(s->block, p, n);
    s->used = n;
  }
  return 1;
}
static inline void msk_sha256_final(msk_sha256_state *s,
                                    unsigned char out[32]) {
  uint64_t bits = s->bytes * 8;
  size_t n = s->used;
  s->block[n++] = 0x80;
  if (n > 56) {
    memset(s->block + n, 0, 64 - n);
    msk_sha_block(s->h, s->block);
    n = 0;
  }
  memset(s->block + n, 0, 56 - n);
  for (unsigned j = 0; j < 8; j++)
    s->block[63 - j] = (unsigned char)(bits >> (j * 8));
  msk_sha_block(s->h, s->block);
  for (unsigned j = 0; j < 8; j++)
    for (unsigned k = 0; k < 4; k++)
      out[j * 4 + k] = (unsigned char)(s->h[j] >> (24 - k * 8));
}
MSK_PROVENANCE_API int mulib_scrape_sha256(msk_view v, unsigned char out[32]) {
  msk_sha256_state s;
  if (!out)
    return 0;
  msk_sha256_init(&s);
  if (!msk_sha256_update(&s, v.p, v.n))
    return 0;
  msk_sha256_final(&s, out);
  return 1;
}
/* Hashes bind the raw document, span, label, method and parent. They are not
 * signatures. */
MSK_PROVENANCE_API int mulib_scrape_provenance_make(
    msk_view doc, size_t off, size_t len, msk_view label, msk_view method,
    const unsigned char parent[32], mulib_scrape_provenance *out) {
  if (!out || !doc.p || off > doc.n || len > doc.n - off || !label.n ||
      !method.n || !label.p || !method.p)
    return 0;
  mulib_scrape_provenance p = {0};
  p.offset = off;
  p.length = len;
  msk_view span = {doc.p + off, len};
  if (!mulib_scrape_sha256(doc, p.document) ||
      !mulib_scrape_sha256(span, p.span))
    return 0;
  char nums[160];
  int count = snprintf(nums, sizeof nums, "%zu:%zu:%zu:%zu:", off, len, label.n,
                       method.n);
  if (count < 0 || (size_t)count >= sizeof nums)
    return 0;
  static const unsigned char zero[32] = {0};
  static const char domain[] = "MULIB-PROVENANCE-1:";
  msk_sha256_state s;
  msk_sha256_init(&s);
  if (!msk_sha256_update(&s, domain, sizeof domain - 1) ||
      !msk_sha256_update(&s, nums, (size_t)count) ||
      !msk_sha256_update(&s, p.document, 32) ||
      !msk_sha256_update(&s, p.span, 32) ||
      !msk_sha256_update(&s, parent ? parent : zero, 32) ||
      !msk_sha256_update(&s, label.p, label.n) ||
      !msk_sha256_update(&s, method.p, method.n))
    return 0;
  msk_sha256_final(&s, p.lineage);
  *out = p;
  return 1;
}
MSK_PROVENANCE_API int
mulib_scrape_provenance_verify(msk_view doc, msk_view label, msk_view method,
                               const unsigned char parent[32],
                               const mulib_scrape_provenance *p) {
  mulib_scrape_provenance q;
  if (!p || !mulib_scrape_provenance_make(doc, p->offset, p->length, label,
                                          method, parent, &q))
    return 0;
  return !memcmp(p->document, q.document, 32) && !memcmp(p->span, q.span, 32) &&
         !memcmp(p->lineage, q.lineage, 32);
}
#undef MSK_PROVENANCE_API
#endif /* __cplusplus */
#endif
