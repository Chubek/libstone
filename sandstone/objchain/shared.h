#ifndef OBJCHAIN_SHARED_H
#define OBJCHAIN_SHARED_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Trusted POSIX libraries only. Symbols remain valid until close. */
void *oc_shared_open(const char *path, char *error, size_t capacity);
void *oc_shared_symbol(void *handle, const char *name, char *error, size_t capacity);
void oc_shared_close(void *handle);
#ifdef __cplusplus
}
#endif
#endif
