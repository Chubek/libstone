#ifndef DOMBUILD_DEPENDENCIES_H
#define DOMBUILD_DEPENDENCIES_H
#include "services.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Paths are relative to the manifest. Selected may be NULL to acquire all.
 * Existing destinations are reused. New destinations are published atomically. */
int dbld_acquire_dependencies(dbld_store *, const char *manifest, const char *selected,
                              int offline, int dry_run);
#ifdef __cplusplus
}
#endif
#endif
