#ifndef LDEMIURGE_H
#define LDEMIURGE_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* All returned strings are owned by the caller. NULL signals failure.
   Inspect demiurge_error() on this thread before the next operation. */
char *demiurge_script(const char *source);
char *demiurge_compile(const char *source);
void demiurge_free(char *result);
const char *demiurge_error(void);
typedef int64_t (*demiurge_host)(const int64_t *operands, size_t count);
/* Execute MLVM ccamr.semantic hex with an integer handle dispatcher. */
int demiurge_execute(const char *hex, demiurge_host dispatch);
#ifdef __cplusplus
}
#endif
#endif
