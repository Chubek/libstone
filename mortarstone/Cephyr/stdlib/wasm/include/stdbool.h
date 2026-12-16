#ifndef _CEPHYR_WASM_STDBOOL_H
#define _CEPHYR_WASM_STDBOOL_H

/* Cephyr freestanding C11 <stdbool.h> for the wasm32 integer-only profile.
 * Pure macros; no target or host ABI dependencies. */

#define bool _Bool
#define true 1
#define false 0
#define __bool_true_false_are_defined 1

#endif /* _CEPHYR_WASM_STDBOOL_H */
