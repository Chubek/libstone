#ifndef _CEPHYR_WASM_STDINT_H
#define _CEPHYR_WASM_STDINT_H

/* Cephyr freestanding C11 <stdint.h> for the wasm32 integer-only ILP32 profile.
 *
 * Exact widths 8/16/32/64 are all provided. The 64-bit types are long long
 * (long is only 32-bit here), pointer-width types are 32-bit int, and
 * intmax_t is long long. This is target-correct for --target=wasm32; it does
 * NOT reuse the bundled Linux LP64 stdint.h, where int64_t/intmax_t are long.
 *
 * Header-only: typedefs, limit macros and constant macros only, no functions.
 * No host ABI macros (__linux__, __LP64__, __x86_64__, ...) are used. */

typedef signed char        int8_t;
typedef unsigned char      uint8_t;
typedef short              int16_t;
typedef unsigned short     uint16_t;
typedef int                int32_t;
typedef unsigned int       uint32_t;
typedef long long          int64_t;
typedef unsigned long long uint64_t;

/* Least-width and fast-width types. The Wasm backend canonicalizes every
 * subword value to its i64 computational representation, so no single width
 * is observably faster; to match the bundled libc convention we keep the
 * least/fast types equal to the exact-width types. */
typedef int8_t   int_least8_t;    typedef uint8_t   uint_least8_t;
typedef int16_t  int_least16_t;   typedef uint16_t  uint_least16_t;
typedef int32_t  int_least32_t;   typedef uint32_t  uint_least32_t;
typedef int64_t  int_least64_t;   typedef uint64_t  uint_least64_t;

typedef int8_t   int_fast8_t;     typedef uint8_t   uint_fast8_t;
typedef int16_t  int_fast16_t;    typedef uint16_t  uint_fast16_t;
typedef int32_t  int_fast32_t;    typedef uint32_t  uint_fast32_t;
typedef int64_t  int_fast64_t;    typedef uint64_t  uint_fast64_t;

/* Pointers are 32-bit, so intptr_t/uintptr_t are 32-bit int. */
typedef int                intptr_t;
typedef unsigned int       uintptr_t;
/* Greatest-width integer types are the 64-bit long long types. */
typedef long long          intmax_t;
typedef unsigned long long uintmax_t;

/* ---- Exact-width limits ---- */
#define INT8_MIN   (-127 - 1)
#define INT8_MAX   127
#define UINT8_MAX  255
#define INT16_MIN  (-32767 - 1)
#define INT16_MAX  32767
#define UINT16_MAX 65535
#define INT32_MIN  (-2147483647 - 1)
#define INT32_MAX  2147483647
#define UINT32_MAX 4294967295U
#define INT64_MIN  (-9223372036854775807LL - 1LL)
#define INT64_MAX  9223372036854775807LL
#define UINT64_MAX 18446744073709551615ULL

/* ---- Least-width limits ---- */
#define INT_LEAST8_MIN   INT8_MIN
#define INT_LEAST8_MAX   INT8_MAX
#define UINT_LEAST8_MAX  UINT8_MAX
#define INT_LEAST16_MIN  INT16_MIN
#define INT_LEAST16_MAX  INT16_MAX
#define UINT_LEAST16_MAX UINT16_MAX
#define INT_LEAST32_MIN  INT32_MIN
#define INT_LEAST32_MAX  INT32_MAX
#define UINT_LEAST32_MAX UINT32_MAX
#define INT_LEAST64_MIN  INT64_MIN
#define INT_LEAST64_MAX  INT64_MAX
#define UINT_LEAST64_MAX UINT64_MAX

/* ---- Fast-width limits ---- */
#define INT_FAST8_MIN   INT8_MIN
#define INT_FAST8_MAX   INT8_MAX
#define UINT_FAST8_MAX  UINT8_MAX
#define INT_FAST16_MIN  INT16_MIN
#define INT_FAST16_MAX  INT16_MAX
#define UINT_FAST16_MAX UINT16_MAX
#define INT_FAST32_MIN  INT32_MIN
#define INT_FAST32_MAX  INT32_MAX
#define UINT_FAST32_MAX UINT32_MAX
#define INT_FAST64_MIN  INT64_MIN
#define INT_FAST64_MAX  INT64_MAX
#define UINT_FAST64_MAX UINT64_MAX

/* ---- Pointer / max / other-type limits ---- */
#define INTPTR_MIN       INT32_MIN
#define INTPTR_MAX       INT32_MAX
#define UINTPTR_MAX      UINT32_MAX
#define INTMAX_MIN       INT64_MIN
#define INTMAX_MAX       INT64_MAX
#define UINTMAX_MAX      UINT64_MAX
#define PTRDIFF_MIN      INT32_MIN
#define PTRDIFF_MAX      INT32_MAX
#define SIZE_MAX         UINT32_MAX
#define SIG_ATOMIC_MIN   INT32_MIN
#define SIG_ATOMIC_MAX   INT32_MAX
/* wchar_t is signed 32-bit int here. */
#define WCHAR_MIN        INT32_MIN
#define WCHAR_MAX        INT32_MAX
#define WINT_MIN         0U
#define WINT_MAX         UINT32_MAX

/* ---- Constant macros ----
 * 64-bit and intmax constants carry the LL/ULL suffix because long is 32-bit
 * in this profile (the bundled LP64 header uses the L/UL suffix instead). */
#define INT8_C(value)   value
#define UINT8_C(value)  value
#define INT16_C(value)  value
#define UINT16_C(value) value
#define INT32_C(value)  value
#define UINT32_C(value) value##U
#define INT64_C(value)  value##LL
#define UINT64_C(value) value##ULL
#define INTMAX_C(value) value##LL
#define UINTMAX_C(value) value##ULL

#endif /* _CEPHYR_WASM_STDINT_H */
