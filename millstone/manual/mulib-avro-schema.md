# Avro record schema parsing and resolution

[Data exchange IDL details](exchange-idl.md) · [Header](../kernels/mulib-avro-schema.h)

Implementation: `MULIB_IMPL_AVRO_SCHEMA`. Also define RECORD_IDL and JSON dependency closure.

See the shared manual for exact grammar, supported assertions, ownership,
error results, limits, tests, and interoperability boundaries.

<!-- manual-interface -->
## Public header reference

<details>
<summary>Types, constants, and declarations</summary>

```c
/** @file mulib-avro-schema.h
 * @brief Reflect a standalone flat Avro record schema (primitive fields,
 * arrays of primitives, two-way nullable unions and checked defaults).
 * Define MULIB_IMPL_AVRO_SCHEMA, MULIB_IMPL_RECORD_IDL, JSON dependencies. */
#ifndef MULIB_AVRO_SCHEMA_H
#define MULIB_AVRO_SCHEMA_H
#include "mulib-record-idl.h"
#include "mulib-json.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Fails atomically, rejects unsupported aliases, logical types and named
 * dependencies rather than silently erasing them. */
int mulib_avro_schema_parse(const char *source,size_t length,
 mulib_record_schema_t *out,mulib_record_idl_error_t *error);
/* Writer and reader must designate exact same named record. The common
 * evolution checker is conservative; this function additionally supports
 * primitive Avro promotions for fields present in both records. */
mulib_record_compat_t mulib_avro_schema_resolve(const mulib_record_schema_t *writer,
 const mulib_record_schema_t *reader,mulib_record_compat_error_t *error);
#ifdef __cplusplus
}
#endif
#endif
```

</details>
<!-- /manual-interface -->
