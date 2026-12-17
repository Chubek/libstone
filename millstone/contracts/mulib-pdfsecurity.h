/** @file mulib-pdfsecurity.h
 * @brief PDF standard security dictionary and permission policy emission.
 * ISO C11, no third-party libraries. Define MULIB_IMPL_PDFSECURITY once.
 * Public implementation depends on mulib-typecore.h (MULIB_IMPL_TYPECORE).
 * See manual/mulib-pdfsecurity.md for scope and limitations.
 */
#ifndef MULIB_PDFSECURITY_H
#define MULIB_PDFSECURITY_H
#include "mulib-typecore.h"
#include <math.h>
#ifdef __cplusplus
extern "C" {
#endif
/** Capability grants, independent of their PDF permission bit positions. */
enum
{
  MULIB_PDFSECURITY_PRINT = 1u << 0,
  MULIB_PDFSECURITY_MODIFY = 1u << 1,
  MULIB_PDFSECURITY_COPY = 1u << 2,
  MULIB_PDFSECURITY_ANNOTATE = 1u << 3,
  MULIB_PDFSECURITY_FILL = 1u << 4,
  MULIB_PDFSECURITY_ACCESSIBILITY = 1u << 5,
  MULIB_PDFSECURITY_ASSEMBLE = 1u << 6,
  MULIB_PDFSECURITY_HIGH_PRINT = 1u << 7,
  MULIB_PDFSECURITY_ALL = 0xFFu
};
/** Translate capability grants into a PDF /P permission value. Reserved
 * bits are filled according to the standard security handler. */
int32_t mulib_pdfsecurity_permissions (unsigned grants);
/** Test one or more capability grants against a /P value. */
int mulib_pdfsecurity_check (int32_t permissions, unsigned grants);
/** Emit a standard security handler dictionary for revisions 2, 3 or 4.
 * owner and user receive the 32-byte /O and /U entries produced by a caller's
 * password handler; this module formats the dictionary but does not derive
 * keys or encrypt streams. key_bits is 40 for R2, 40..128 for R3 and 128 for
 * R4. Returns 1 on success and leaves out unchanged on failure. */
int mulib_pdfsecurity_dictionary (int revision, unsigned key_bits,
                                  int32_t permissions,
                                  const unsigned char owner[32],
                                  const unsigned char user[32],
                                  mulib_typecore_buf_t *out);
/** Emit a trailer /ID array containing the same 16-byte identifier twice. */
int mulib_pdfsecurity_trailer_id (const unsigned char id[16],
                                  mulib_typecore_buf_t *out);
#ifdef __cplusplus
}
#endif
#endif /* MULIB_PDFSECURITY_H */
#if defined(MULIB_IMPL_PDFSECURITY) && !defined(MULIB_PDFSECURITY_H_IMPLEMENTED)
#define MULIB_PDFSECURITY_H_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
static const uint32_t mulib_pdfsecurity_bits_[8] = {
  (uint32_t)1 << 2, (uint32_t)1 << 3, (uint32_t)1 << 4,
  (uint32_t)1 << 5, (uint32_t)1 << 8, (uint32_t)1 << 9,
  (uint32_t)1 << 10, (uint32_t)1 << 11
};
int32_t
mulib_pdfsecurity_permissions (unsigned grants)
{
  uint32_t value = 0xFFFFF0C0u;
  for (unsigned i = 0; i < 8; ++i)
    if (grants & (1u << i))
      value |= mulib_pdfsecurity_bits_[i];
  return (int32_t)value;
}
int
mulib_pdfsecurity_check (int32_t permissions, unsigned grants)
{
  if (grants & ~(unsigned)MULIB_PDFSECURITY_ALL)
    return 0;
  for (unsigned i = 0; i < 8; ++i)
    if ((grants & (1u << i))
        && !((uint32_t)permissions & mulib_pdfsecurity_bits_[i]))
      return 0;
  return 1;
}
#include "detail/mulib-pdfemit.h"
static int
mulib_pdfsecurity_hex_ (mulib_typecore_buf_t *b, const unsigned char *bytes,
                        size_t count)
{
  static const char digits[] = "0123456789ABCDEF";
  for (size_t i = 0; i < count; ++i)
    {
      unsigned char pair[2] = { (unsigned char)digits[bytes[i] >> 4],
                                (unsigned char)digits[bytes[i] & 15u] };
      if (!mulib_typecore_append (b, pair, sizeof (pair)))
        return 0;
    }
  return 1;
}
int
mulib_pdfsecurity_dictionary (int revision, unsigned key_bits,
                              int32_t permissions,
                              const unsigned char owner[32],
                              const unsigned char user[32],
                              mulib_typecore_buf_t *out)
{
  uint32_t p = (uint32_t)permissions;
  mulib_typecore_buf_t b = { 0 };
  int ok;
  if (!out || !owner || !user)
    return 0;
  if (revision == 2)
    ok = key_bits == 40;
  else if (revision == 3)
    ok = key_bits >= 40 && key_bits <= 128 && key_bits % 8 == 0;
  else if (revision == 4)
    ok = key_bits == 128;
  else
    ok = 0;
  if (!ok || (p & 3u) != 0 || (p & 0xFFFFF0C0u) != 0xFFFFF0C0u)
    return 0;
  ok = mulib_pdfemit_fmt (&b, "<< /Filter /Standard /V %d /R %d",
                          revision == 2 ? 1 : revision == 3 ? 2 : 4, revision);
  if (ok && revision != 4)
    ok = mulib_pdfemit_fmt (&b, " /Length %u", key_bits);
  if (ok && revision == 4)
    ok = mulib_typecore_text (
        &b, " /CF << /StdCF << /CFM /V2 /Length 16 /AuthEvent /DocOpen >> >>"
            " /StmF /StdCF /StrF /StdCF");
  ok = ok && mulib_pdfemit_fmt (&b, " /P %ld /O <", (long)permissions)
       && mulib_pdfsecurity_hex_ (&b, owner, 32)
       && mulib_typecore_text (&b, "> /U <")
       && mulib_pdfsecurity_hex_ (&b, user, 32)
       && mulib_typecore_text (&b, "> >>");
  return mulib_pdfemit_finish (out, &b, ok);
}
int
mulib_pdfsecurity_trailer_id (const unsigned char id[16],
                              mulib_typecore_buf_t *out)
{
  mulib_typecore_buf_t b = { 0 };
  if (!out || !id)
    return 0;
  int ok = mulib_typecore_text (&b, "[<")
           && mulib_pdfsecurity_hex_ (&b, id, 16)
           && mulib_typecore_text (&b, "> <")
           && mulib_pdfsecurity_hex_ (&b, id, 16)
           && mulib_typecore_text (&b, ">]");
  return mulib_pdfemit_finish (out, &b, ok);
}
#ifdef __cplusplus
}
#endif
#endif
