# Record IDL reflection and evolution

[Data exchange IDL details](exchange-idl.md) · [Header](../kernels/mulib-record-idl.h)

Implementation: `MULIB_IMPL_RECORD_IDL`. No external dependencies.

See the shared manual for exact grammar, supported assertions, ownership,
error results, limits, tests, and interoperability boundaries.

<!-- manual-interface -->
## Public header reference

<details>
<summary>Types, constants, and declarations</summary>

```c
/** @file mulib-record-idl.h
 * @brief Fixed-capacity flat-record reflection for selected IDL dialects.
 * This intentionally retains dialect-specific types and field identity rules;
 * it is not a universal lossy JSON type model. Define MULIB_IMPL_RECORD_IDL. */
#ifndef MULIB_RECORD_IDL_H
#define MULIB_RECORD_IDL_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define MULIB_RECORD_IDL_MAX_FIELDS 128
#define MULIB_RECORD_IDL_MAX_RESERVED 128
#define MULIB_RECORD_IDL_NAME 128
typedef enum mulib_record_idl_dialect {
  MULIB_RECORD_PROTO3=1,MULIB_RECORD_THRIFT,MULIB_RECORD_ASN1,
  MULIB_RECORD_WIT,MULIB_RECORD_CDDL,MULIB_RECORD_AVRO
} mulib_record_idl_dialect_t;
enum { MULIB_RECORD_OPTIONAL=1, MULIB_RECORD_REPEATED=2, MULIB_RECORD_IMPLICIT=4,
       MULIB_RECORD_HAS_DEFAULT=8, MULIB_RECORD_NULLABLE=16, MULIB_RECORD_REQUIRED=32 };
typedef struct mulib_record_field {
  char name[MULIB_RECORD_IDL_NAME];
  char type[MULIB_RECORD_IDL_NAME];
  int32_t number; /* 0 if the dialect has no explicit field number */
  unsigned flags;
  char default_value[256]; /* exact lexical default; used only when HAS_DEFAULT */
} mulib_record_field_t;
typedef struct mulib_record_reserved {
  int32_t first,last; /* inclusive IDs; both 0 for a reserved name */
  char name[MULIB_RECORD_IDL_NAME];
} mulib_record_reserved_t;
typedef struct mulib_record_schema {
  mulib_record_idl_dialect_t dialect;
  char name[MULIB_RECORD_IDL_NAME],scope[MULIB_RECORD_IDL_NAME];
  size_t field_count,reserved_count;
  mulib_record_field_t fields[MULIB_RECORD_IDL_MAX_FIELDS];
  mulib_record_reserved_t reserved[MULIB_RECORD_IDL_MAX_RESERVED];
} mulib_record_schema_t;
typedef struct mulib_record_idl_error {
  size_t offset;
  const char *message;
} mulib_record_idl_error_t;
/* On failure *out is unchanged. Byte spans need no terminator. */
int mulib_record_idl_parse(mulib_record_idl_dialect_t dialect,const char *source,
 size_t length,mulib_record_schema_t *out,mulib_record_idl_error_t *error);
/* Verify fixed-array ABI invariants, unique identities, reserved conflicts.
 * Does not certify a manually constructed record against the source grammar. */
int mulib_record_schema_check(const mulib_record_schema_t *schema);
/* Compare writer to reader. SAME_ID_TYPE=0 means no modeled field mismatch,
 * not general wire compatibility across arbitrary schemas. */
typedef enum mulib_record_compat {
 MULIB_RECORD_COMPATIBLE=0, MULIB_RECORD_BAD_SCHEMA, MULIB_RECORD_CHANGED_IDENTITY,
 MULIB_RECORD_CHANGED_TYPE, MULIB_RECORD_REQUIRED_ADDITION,
 MULIB_RECORD_REMOVED_FIELD, MULIB_RECORD_REUSED_NUMBER, MULIB_RECORD_CHANGED_DEFAULT,
 MULIB_RECORD_ORDER_CHANGED
} mulib_record_compat_t;
enum { MULIB_RECORD_READER_IGNORES_UNKNOWN=1, MULIB_RECORD_REQUIRE_RESERVED_REMOVALS=2 };
typedef struct mulib_record_compat_error {
 mulib_record_compat_t code;
 size_t writer_index, reader_index; /* SIZE_MAX if absent */
} mulib_record_compat_error_t;
mulib_record_compat_t mulib_record_schema_compatible(const mulib_record_schema_t *writer,
 const mulib_record_schema_t *reader,unsigned policy,mulib_record_compat_error_t *error);
#ifdef __cplusplus
}
#endif
#endif
```

</details>
<!-- /manual-interface -->
