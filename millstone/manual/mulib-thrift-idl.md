# Thrift IDL parser

[Data exchange IDL details](exchange-idl.md) · [Header](../kernels/mulib-thrift-idl.h)

Implementation: `MULIB_IMPL_RECORD_IDL`. The wrapper invokes the native Thrift grammar in mulib-record-idl.h.

See the shared manual for exact grammar, supported assertions, ownership,
error results, limits, tests, and interoperability boundaries.

<!-- manual-interface -->
## Public header reference

<details>
<summary>Types, constants, and declarations</summary>

```c
/** @file mulib-thrift-idl.h
 * @brief Thrift struct field parser. Define MULIB_IMPL_RECORD_IDL.
 * See mulib-record-idl.h for ownership, limits and compatibility checks. */
#ifndef MULIB_THRIFT_IDL_H
#define MULIB_THRIFT_IDL_H
#include "mulib-record-idl.h"
static inline int mulib_thrift_idl_parse(const char *source,size_t size,
 mulib_record_schema_t*out,mulib_record_idl_error_t*error){
 return mulib_record_idl_parse(MULIB_RECORD_THRIFT,source,size,out,error);
}
#endif
```

</details>
<!-- /manual-interface -->
