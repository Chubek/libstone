# CDDL fixed-map schemas

[Data exchange IDL details](exchange-idl.md) · [Header](../kernels/mulib-cddl.h)

Implementation: `MULIB_IMPL_RECORD_IDL (parser), MULIB_IMPL_CDDL (validation)`. Validation additionally uses the JSON dependency closure.

See the shared manual for exact grammar, supported assertions, ownership,
error results, limits, tests, and interoperability boundaries.

<!-- manual-interface -->
## Public header reference

<details>
<summary>Types, constants, and declarations</summary>

```c
/** @file mulib-cddl.h
 * @brief A CDDL fixed-map subset: scalar entries, optional fields, and
 * validation of the JSON projection. Define MULIB_IMPL_RECORD_IDL;
 * for validation also MULIB_IMPL_CDDL and the JSON dependencies. */
#ifndef MULIB_CDDL_H
#define MULIB_CDDL_H
#include "mulib-record-idl.h"
#include "mulib-json.h"
static inline int mulib_cddl_parse(const char *source,size_t size,
 mulib_record_schema_t*out,mulib_record_idl_error_t*error){
 return mulib_record_idl_parse(MULIB_RECORD_CDDL,source,size,out,error);
}
#ifdef __cplusplus
extern "C" {
#endif
/* 1 matches; 0 doesn't; -1 invalid record or unsupported projection
 * (bytes, explicit float formats, numbers outside exact integer range).
 * Missing/extra names must obey fixed map membership. */
int mulib_cddl_validate_json(const mulib_record_schema_t *schema,const mulib_json_t *value);
#ifdef __cplusplus
}
#endif
#endif
```

</details>
<!-- /manual-interface -->
