#ifndef _CEPHYR_WASM_LIMITS_H
#define _CEPHYR_WASM_LIMITS_H

/* Cephyr freestanding C11 <limits.h> for the wasm32 integer-only ILP32 profile.
 *
 * int is 32-bit, long is 32-bit (ILP32), long long is 64-bit, char is signed.
 * LONG_* therefore use 32-bit values (not the LP64 64-bit values in the
 * bundled libc). LLONG_* are 64-bit. Header-only: no functions, no host ABI
 * macros beyond the standard char-signedness query. */

#define CHAR_BIT 8
#define SCHAR_MIN (-127 - 1)
#define SCHAR_MAX 127
#define UCHAR_MAX 255
#ifdef __CHAR_UNSIGNED__
#define CHAR_MIN 0
#define CHAR_MAX UCHAR_MAX
#else
#define CHAR_MIN SCHAR_MIN
#define CHAR_MAX SCHAR_MAX
#endif
#define SHRT_MIN  (-32767 - 1)
#define SHRT_MAX  32767
#define USHRT_MAX 65535
#define INT_MIN   (-2147483647 - 1)
#define INT_MAX   2147483647
#define UINT_MAX  4294967295U
/* long is 32-bit here, so these bounds match int (with the L/UL suffix). */
#define LONG_MIN  (-2147483647L - 1L)
#define LONG_MAX  2147483647L
#define ULONG_MAX 4294967295UL
/* long long is 64-bit (LL/ULL suffix). */
#define LLONG_MIN  (-9223372036854775807LL - 1LL)
#define LLONG_MAX  9223372036854775807LL
#define ULLONG_MAX 18446744073709551615ULL
/* The bundled runtime supports only the single-byte C locale. */
#define MB_LEN_MAX 1

#endif /* _CEPHYR_WASM_LIMITS_H */
