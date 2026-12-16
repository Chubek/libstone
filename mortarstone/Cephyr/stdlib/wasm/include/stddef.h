#ifndef _CEPHYR_WASM_STDDEF_H
#define _CEPHYR_WASM_STDDEF_H

/* Cephyr freestanding C11 <stddef.h> for the wasm32 integer-only profile
 * (--target=wasm32-unknown-unknown / --target=wasm32).
 *
 * Profile: ILP32 (int, long and pointers are 32-bit; long long is 64-bit),
 * signed char, 32-bit signed wchar_t. There is no linear memory, no general
 * pointer objects, no floating point, no aggregates, no heap and no I/O.
 * This header therefore defines only object types the integer frontend can
 * represent; it declares no functions and depends on no host ABI macros.
 *
 * These are standalone definitions, not wrappers around the bundled Linux
 * LP64 stdlib. Add this directory with -I; the Wasm target does not add any
 * standard headers automatically. See ../README.md for the full profile. */

/* Result of sizeof: the 32-bit unsigned int used as the Wasm size type
 * (the frontend's size_type()/sizeof result for wasm32). */
typedef unsigned int size_t;

/* Result of subtracting two pointers: 32-bit signed int (pointers are 32-bit). */
typedef int ptrdiff_t;

/* wchar_t is a signed 32-bit int in this profile (wchar_signed = 1). */
typedef int wchar_t;

/* max_align_t: the greatest fundamental alignment available here is the
 * 8-byte alignment of the 64-bit integer types. There is no floating-point
 * or extended type requiring a larger fundamental alignment, and defining
 * this as a struct would introduce an aggregate this profile does not
 * support, so it is a plain scalar typedef. */
typedef long long max_align_t;

/* Null pointer constant. The profile has no usable pointer objects, so use
 * the integer-constant-0 form (C11 6.3.2.3) rather than a (void *) cast. */
#ifndef NULL
#define NULL 0
#endif

/* offsetof needs struct/union (aggregate) support to be used; the macro
 * definition itself is harmless. __builtin_offsetof is a frontend builtin,
 * matching the bundled libc. */
#define offsetof(type, member) __builtin_offsetof(type, member)

#endif /* _CEPHYR_WASM_STDDEF_H */
