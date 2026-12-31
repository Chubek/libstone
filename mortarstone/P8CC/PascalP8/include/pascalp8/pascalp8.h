#ifndef PASCALP8_H
#define PASCALP8_H
#include <p8code/p8code.h>
#ifdef __cplusplus
extern "C" {
#endif
#define PASCALP8_ABI_VERSION 1u
/* Compile the source into canonical, verified P8BC. With output == NULL,
 * query the required length. On BUFFER, *length is the required length and
 * the output is untouched. On INVALID/INTERNAL, neither length nor output
 * changes. Diagnostics are caller-owned, NUL-terminated if capacity > 0.
 * Output bytes are accepted by p8code_load; there are no host grants. */
p8code_status pascalp8_compile(const char* source,size_t source_length,
                             uint8_t* output,size_t* length,
                             char* diagnostic,size_t diagnostic_capacity);
#ifdef __cplusplus
}
#endif
#endif
