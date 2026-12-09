#ifndef _CEPHYR_WASM_STDALIGN_H
#define _CEPHYR_WASM_STDALIGN_H

/* Cephyr freestanding C11 <stdalign.h> for the wasm32 integer-only profile.
 * Pure macros; no target or host ABI dependencies. */

#define alignof _Alignof
#define __alignof_is_defined 1
#define alignas _Alignas
#define __alignas_is_defined 1

#endif /* _CEPHYR_WASM_STDALIGN_H */
