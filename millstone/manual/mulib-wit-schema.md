# WIT record parser

[Data exchange IDL details](exchange-idl.md) · [Header](../kernels/mulib-wit-schema.h)

Implementation: `MULIB_IMPL_RECORD_IDL`. The wrapper invokes the native WIT record grammar in mulib-record-idl.h. Existing mulib-wit.h generates record fragments.

See the shared manual for exact grammar, supported assertions, ownership,
error results, limits, tests, and interoperability boundaries.

<!-- manual-interface -->
## Public header reference

<details>
<summary>Types, constants, and declarations</summary>

```c
/** @file mulib-wit-schema.h
 * @brief WIT flat record parser. Define MULIB_IMPL_RECORD_IDL.
 * See mulib-record-idl.h for ownership, limits and compatibility checks. */
#ifndef MULIB_WIT_SCHEMA_H
#define MULIB_WIT_SCHEMA_H
#include "mulib-record-idl.h"
static inline int mulib_wit_schema_parse(const char *source,size_t size,
 mulib_record_schema_t*out,mulib_record_idl_error_t*error){
 return mulib_record_idl_parse(MULIB_RECORD_WIT,source,size,out,error);
}
#endif
```

</details>
<!-- /manual-interface -->
