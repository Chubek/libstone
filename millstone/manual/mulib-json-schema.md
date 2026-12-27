# JSON Schema structural validation

[Data exchange IDL details](exchange-idl.md) · [Header](../kernels/mulib-json-schema.h)

Implementation: `MULIB_IMPL_JSON_SCHEMA`. Also define JSON dependency closure; link -lm.

See the shared manual for exact grammar, supported assertions, ownership,
error results, limits, tests, and interoperability boundaries.

<!-- manual-interface -->
## Public header reference

<details>
<summary>Types, constants, and declarations</summary>

```c
/** @file mulib-json-schema.h
 * @brief Bounded, fail-closed JSON Schema 2020-12 structural subset.
 * Define MULIB_IMPL_JSON_SCHEMA plus the JSON dependencies. */
#ifndef MULIB_JSON_SCHEMA_H
#define MULIB_JSON_SCHEMA_H
#include "mulib-json.h"
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum mulib_jschema_result {
  MULIB_JSCHEMA_VALID=1, MULIB_JSCHEMA_INVALID=0,
  MULIB_JSCHEMA_SCHEMA_ERROR=-1, MULIB_JSCHEMA_LIMIT=-2
} mulib_jschema_result_t;
typedef struct mulib_jschema_limits {
  size_t depth; /* 0: 64 */
  size_t steps; /* 0: 1000000 */
} mulib_jschema_limits_t;
typedef struct mulib_jschema_error {
  const char *keyword; /* static string; NULL on success */
  size_t depth;
} mulib_jschema_error_t;
mulib_jschema_result_t mulib_jschema_validate(const mulib_json_t *schema,
    const mulib_json_t *instance, const mulib_jschema_limits_t *limits,
    mulib_jschema_error_t *error);
#ifdef __cplusplus
}
#endif
#endif
```

</details>
<!-- /manual-interface -->
