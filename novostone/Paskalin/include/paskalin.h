#ifndef PASKALIN_H
#define PASKALIN_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct pask_program pask_program;
/* Accepts PGL text or a PBC1 buffer. Returns NULL on failure. */
pask_program *pask_load(const void *bytes, size_t length);
void pask_free(pask_program *program);
/* inputs is a record literal such as "{x:10,y:4}". Pass NULL for no inputs.
   A NULL graph selects the entry. Release the returned record with pask_release. */
char *pask_run(const pask_program *program, const char *graph, const char *inputs, size_t workers);
void pask_release(char *result);
/* Thread-local. Valid until the next load or run on this thread. */
const char *pask_error(void);
#ifdef __cplusplus
}
#endif
#endif
