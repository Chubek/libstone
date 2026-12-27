# Native XML schema validation

[Data exchange IDL details](exchange-idl.md) · [Header](../kernels/mulib-xml-schema.h)

Implementation: `MULIB_IMPL_XML_SCHEMA`. Optional libxml2 headers and library; link pkg-config libxml-2.0 flags.

See the shared manual for exact grammar, supported assertions, ownership,
error results, limits, tests, and interoperability boundaries.

<!-- manual-interface -->
## Public header reference

<details>
<summary>Types, constants, and declarations</summary>

```c
/** @file mulib-xml-schema.h
 * @brief Optional libxml2 XSD 1.0, Relax NG XML syntax and restricted
 * Schematron validator. In-memory UTF-8, no DTD/import/include processing.
 * Define MULIB_IMPL_XML_SCHEMA and compile with libxml2 flags. */
#ifndef MULIB_XML_SCHEMA_H
#define MULIB_XML_SCHEMA_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum mulib_xml_schema_kind {
 MULIB_XML_XSD=1,MULIB_XML_RELAXNG,MULIB_XML_SCHEMATRON
} mulib_xml_schema_kind_t;
typedef enum mulib_xml_schema_result {
 MULIB_XML_SCHEMA_VALID=1,MULIB_XML_SCHEMA_INVALID=0,
 MULIB_XML_SCHEMA_ERROR=-1,MULIB_XML_SCHEMA_DOCUMENT_ERROR=-2,
 MULIB_XML_SCHEMA_LIMIT=-3,MULIB_XML_SCHEMA_BACKEND_ERROR=-4
} mulib_xml_schema_result_t;
typedef struct mulib_xml_schema mulib_xml_schema_t;
typedef struct mulib_xml_schema_error {
 mulib_xml_schema_result_t code;
 const char *message; /* static string */
} mulib_xml_schema_error_t;
/* Compile a standalone schema. No network/filesystem I/O requested. */
mulib_xml_schema_t *mulib_xml_schema_compile(mulib_xml_schema_kind_t kind,
 const char *src,size_t length,mulib_xml_schema_error_t *error);
mulib_xml_schema_result_t mulib_xml_schema_validate(const mulib_xml_schema_t *schema,
 const char *xml,size_t length,mulib_xml_schema_error_t *error);
void mulib_xml_schema_destroy(mulib_xml_schema_t *);
#ifdef __cplusplus
}
#endif
#endif
```

</details>
<!-- /manual-interface -->
