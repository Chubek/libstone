/* Use the existing MuLIB kernel for portable SHA-256 lock digests. */
#define MULIB_HASH_NO_INTRINSICS
#define MULIB_IMPL_SHA
#include "mulib-sha.h"
