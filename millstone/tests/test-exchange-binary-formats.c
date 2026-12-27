#define MULIB_IMPL_BUFFER
#define MULIB_IMPL_UTF8
#include "mulib-bare.h"
#include "mulib-bencode.h"
#include "mulib-binn.h"
#include "mulib-bjdata.h"
#include "mulib-bson-native.h"
#include "mulib-cbor-native.h"
#include "mulib-flexbuffers.h"
#include "mulib-ion-binary.h"
#include "mulib-messagepack-native.h"
#include "mulib-rlp.h"
#include "mulib-smile.h"
#include "mulib-ssz.h"
#include "mulib-ubjson.h"
#include "mulib-xdr.h"
#include <assert.h>

typedef int (*valid_fn) (const void *, size_t);
static void
truncations (valid_fn valid, const unsigned char *p, size_t n)
{
  assert (valid (p, n));
  for (size_t j = 0; j < n; ++j)
    assert (!valid (p, j));
}
static int
bson_valid (const void *p, size_t n)
{
  mulib_bin_slice s;
  return mulib_bson_native_document (p, n, &s);
}
static int
smile_valid (const void *p, size_t n)
{
  mulib_bin_item i;
  return mulib_smile_document (p, n, &i);
}
static void
fixtures (void)
{
  static const unsigned char cb[]
      = { 0xa1, 0x61, 'x', 0xd8, 0x25, 0x43, 0, 1, 2 };
  static const unsigned char mp[]
      = { 0x82, 0xa1, 'a', 0xc4, 2, 0, 255, 0xa1, 'b', 0xd5, 0xff, 0xff, 0 };
  static const unsigned char bs[]
      = { 16, 0, 0, 0, 5, 'b', 0, 3, 0, 0, 0, 0, 1, 2, 3, 0 };
  static const unsigned char ub[] = { '[', '$', 'I', '#', 'U', 2, 0, 2, 0, 3 };
  static const unsigned char bj[] = { '[', '$', 'u', '#', 'U', 2, 2, 0, 3, 0 };
  static const unsigned char bn[]
      = { 0xe2, 0x11, 1,   5,   'h', 'e', 'l', 'l', 'o',
          0xa0, 5,    'w', 'o', 'r', 'l', 'd', 0 };
  static const unsigned char sm[]
      = { 0x3a, 0x29, 0x0a, 0, 0xfa, 0x80, 'x', 0xc2, 0xfb };
  static const unsigned char rl[]
      = { 0xc8, 0x83, 'c', 'a', 't', 0x83, 'd', 'o', 'g' };
  static const unsigned char flex[] = { 42, 8, 1 };
  static const unsigned char ion[] = { 0xe0, 1, 0, 0xea, 0x21, 42 };
  static const unsigned char indefinite[] = { 0xbf, 0x62, 'x',  'y',
                                              0x5f, 0x41, 0x01, 0x42,
                                              0x02, 0x03, 0xff, 0xff };
  truncations (mulib_cbor_native_validate, cb, sizeof cb);
  truncations (mulib_cbor_native_validate, indefinite, sizeof indefinite);
  truncations (mulib_messagepack_native_validate, mp, sizeof mp);
  truncations (bson_valid, bs, sizeof bs);
  truncations (mulib_bencode_validate, (const unsigned char *)"d1:xi42ee", 9);
  truncations (mulib_rlp_validate, rl, sizeof rl);
  truncations (mulib_ubjson_validate, ub, sizeof ub);
  truncations (mulib_bjdata_validate, bj, sizeof bj);
  truncations (mulib_binn_validate, bn, sizeof bn);
  truncations (smile_valid, sm, sizeof sm);
  truncations (mulib_flexbuffers_validate, flex, sizeof flex);
  assert (mulib_ion_binary_validate (ion, sizeof ion));
  assert (!mulib_ion_binary_validate (ion, sizeof ion - 1));
  assert (!mulib_cbor_native_validate ("\x9f\x01", 2));
  assert (!mulib_cbor_native_validate ("\x7f\x41"
                                       "a\xff",
                                       4));
  assert (!mulib_messagepack_native_validate ("\xc1", 1));
  assert (!mulib_bencode_validate ("i-0e", 4));
  assert (!mulib_bencode_validate ("d1:bi1e1:ai2ee", 14));
  assert (!mulib_rlp_validate ("\x81\x01", 2));
  assert (!mulib_ubjson_validate ("[$Z#U\x01x", 7));
  mulib_bin_item invalid;
  assert (
      !mulib_smile_document ("\x3a\x29\x0a\x01\xfa\x40\xc0\xfb", 8, &invalid));
}
static void
builders (void)
{
  mulib_buffer_t b = { NULL, 0, 0 }, tmp = { NULL, 0, 0 };
  mulib_bin_cursor c;
  mulib_bin_item i;
  mulib_bin_slice s;
  assert (mulib_cbor_native_put_head (&b, 4, 3));
  assert (mulib_cbor_native_put_head (&b, 0, UINT64_MAX));
  assert (mulib_cbor_native_put_float_bits (&b, 16, 0x3c00));
  assert (mulib_cbor_native_put_string (&b, 0, "\0a", 2));
  assert (mulib_cbor_native_validate (b.data, b.length));
  c = mulib_bin_cursor_make (b.data, b.length);
  assert (mulib_cbor_native_next (&c, &i) && i.number == 3
          && i.kind == MULIB_BIN_ARRAY);
  c = mulib_bin_cursor_make (i.payload.data, i.payload.length);
  assert (mulib_cbor_native_next (&c, &i) && i.number == UINT64_MAX);
  assert (mulib_cbor_native_next (&c, &i) && i.kind == MULIB_BIN_FLOAT
          && i.tag == 16 && i.number == 0x3c00);
  b.length = 0;
  assert (mulib_messagepack_native_put_container (&b, 0, 3));
  assert (mulib_messagepack_native_put_uint (&b, UINT64_MAX));
  assert (mulib_messagepack_native_put_int (&b, INT64_MIN));
  assert (
      mulib_messagepack_native_put_payload (&b, MULIB_BIN_EXT, 255, "\0", 1));
  assert (mulib_messagepack_native_validate (b.data, b.length));
  c = mulib_bin_cursor_make (b.data, b.length);
  assert (mulib_messagepack_native_next (&c, &i) && i.number == 3);
  b.length = 0;
  assert (mulib_bson_native_put_binary (&tmp, "b", 1, 2, "\0a", 2));
  assert (mulib_bson_native_put_document (&b, tmp.data, tmp.length)
          && mulib_bson_native_document (b.data, b.length, &s));
  c = mulib_bin_cursor_make (s.data, s.length);
  mulib_bson_native_element e;
  assert (mulib_bson_native_next (&c, &e) && e.type == 5
          && e.value.length == 11);
  b.length = 0;
  tmp.length = 0;
  assert (mulib_bencode_put_bytes (&tmp, "x", 1)
          && mulib_bencode_put_integer (&tmp, "18446744073709551616", 20));
  assert (mulib_bencode_put_container (&b, 1, tmp.data, tmp.length)
          && mulib_bencode_validate (b.data, b.length));
  b.length = 0;
  tmp.length = 0;
  assert (mulib_rlp_put (&tmp, 0, "hello", 5) && mulib_rlp_put_uint (&tmp, 0)
          && mulib_rlp_put (&b, 1, tmp.data, tmp.length));
  assert (mulib_rlp_validate (b.data, b.length));
  b.length = 0;
  assert (mulib_bare_put_uint (&b, UINT64_MAX)
          && mulib_bare_put_int (&b, INT64_MIN)
          && mulib_bare_put_bytes (&b, 1, "", 0));
  c = mulib_bin_cursor_make (b.data, b.length);
  uint64_t u;
  int64_t v;
  assert (mulib_bare_get_uint (&c, &u) && u == UINT64_MAX
          && mulib_bare_get_int (&c, &v) && v == INT64_MIN);
  assert (mulib_bare_get_bytes (&c, 1, 0, &s) && s.length == 0
          && mulib_bin_exact (c));
  b.length = 0;
  assert (mulib_xdr_put_string (&b, "abc", 3) && b.length == 8
          && b.data[7] == 0);
  c = mulib_bin_cursor_make (b.data, b.length);
  assert (mulib_xdr_get_string (&c, 3, &s) && s.length == 3);
  b.data[7] = 1;
  c.offset = 0;
  assert (!mulib_xdr_get_string (&c, 3, &s) && c.offset == 0);
  b.length = 0;
  unsigned char bit = 5;
  size_t bits;
  assert (mulib_ssz_put_bitlist (&b, &bit, 3) && b.length == 1
          && b.data[0] == 13);
  assert (mulib_ssz_bitlist (b.data, b.length, 3, &bits) && bits == 3);
  static const unsigned char offsets[]
      = { 8, 0, 0, 0, 9, 0, 0, 0, 0xaa, 0xbb, 0xcc };
  size_t positions[] = { 0, 4 };
  mulib_bin_slice slices[2];
  assert (mulib_ssz_offsets (offsets, sizeof offsets, 8, positions, 2, slices)
          && slices[0].length == 1 && slices[1].length == 2);
  b.length = 0;
  assert (mulib_ubjson_put_container (&b, 0, 'U', 2, "\x00\xff", 2)
          && mulib_ubjson_validate (b.data, b.length));
  b.length = 0;
  assert (mulib_bjdata_put_bits (&b, 'u', 0x1234) && b.length == 3
          && b.data[1] == 0x34 && b.data[2] == 0x12);
  b.length = 0;
  tmp.length = 0;
  assert (mulib_binn_put_key (&tmp, "x", 1)
          && mulib_binn_put_scalar (&tmp, 0xa0, "abc", 3));
  assert (mulib_binn_put_container (&b, 0xe2, 1, tmp.data, tmp.length)
          && mulib_binn_validate (b.data, b.length));
  b.length = 0;
  tmp.length = 0;
  assert (mulib_binn_put_id (&tmp, INT32_MIN)
          && mulib_binn_put_scalar (&tmp, 0, NULL, 0));
  assert (mulib_binn_put_container (&b, 0xe1, 1, tmp.data, tmp.length)
          && mulib_binn_validate (b.data, b.length));
  b.length = 0;
  assert (mulib_smile_put_header (&b, 0) && mulib_smile_put_int (&b, INT64_MIN)
          && mulib_smile_document (b.data, b.length, &i)
          && i.number == UINT64_C (0x8000000000000000));
  b.length = 0;
  assert (mulib_smile_put_header (&b, 1)
          && mulib_smile_put_binary (&b, "\0\xff", 2)
          && mulib_smile_document (b.data, b.length, &i)
          && i.payload.length == 2);
  b.length = 0;
  assert (mulib_ion_binary_put_version (&b)
          && mulib_ion_binary_put_int (&b, INT64_MIN)
          && mulib_ion_binary_validate (b.data, b.length));
  b.length = 0;
  assert (mulib_flexbuffers_put_scalar (&b, 2, 1, 42) && b.length == 3
          && b.data[0] == 42 && b.data[1] == 8 && b.data[2] == 1);
  b.length = 0;
  assert (mulib_flexbuffers_put_bytes (&b, 1, "astronomy", 9)
          && mulib_flexbuffers_validate (b.data, b.length));
  mulib_flexbuffers_ref r, child;
  assert (mulib_flexbuffers_root (b.data, b.length, &r)
          && mulib_flexbuffers_scalar (r, &i) && i.payload.length == 9);
  b.length = 0;
  uint64_t vector[] = { 1, 256, UINT64_MAX };
  assert (mulib_flexbuffers_put_uint_vector (&b, vector, 3)
          && mulib_flexbuffers_validate (b.data, b.length));
  assert (mulib_flexbuffers_root (b.data, b.length, &r)
          && mulib_flexbuffers_child (r, 2, &child)
          && mulib_flexbuffers_scalar (child, &i) && i.number == UINT64_MAX);
  mulib_buffer_free (&b);
  mulib_buffer_free (&tmp);
}
static uint32_t rng = 0x76a91b24;
static uint32_t
next_random (void)
{
  rng ^= rng << 13;
  rng ^= rng >> 17;
  rng ^= rng << 5;
  return rng;
}
static void
fuzz (void)
{
  unsigned char p[64];
  for (unsigned j = 0; j < 8000; ++j)
    {
      size_t n = next_random () % sizeof p;
      for (size_t k = 0; k < n; ++k)
        p[k] = (unsigned char)next_random ();
      (void)mulib_cbor_native_validate (p, n);
      (void)mulib_messagepack_native_validate (p, n);
      (void)bson_valid (p, n);
      (void)mulib_bencode_validate (p, n);
      (void)mulib_rlp_validate (p, n);
      (void)mulib_ubjson_validate (p, n);
      (void)mulib_bjdata_validate (p, n);
      (void)mulib_binn_validate (p, n);
      (void)smile_valid (p, n);
      (void)mulib_ion_binary_validate (p, n);
      (void)mulib_flexbuffers_validate (p, n);
    }
}
int
main (void)
{
  fixtures ();
  builders ();
  fuzz ();
  puts ("native binary exchange fixtures, builders, truncations, 8000 "
        "randomized inputs passed");
  return 0;
}
