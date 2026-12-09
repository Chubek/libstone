#ifndef _CEPHYR_WASM_ISO646_H
#define _CEPHYR_WASM_ISO646_H

/* Cephyr freestanding C11 <iso646.h> for the wasm32 integer-only profile.
 * Alternative operator spellings; pure macros, no ABI dependencies. */

#ifndef __cplusplus
#define and    &&
#define and_eq &=
#define bitand &
#define bitor  |
#define compl  ~
#define not    !
#define not_eq !=
#define or     ||
#define or_eq  |=
#define xor    ^
#define xor_eq ^=
#endif

#endif /* _CEPHYR_WASM_ISO646_H */
