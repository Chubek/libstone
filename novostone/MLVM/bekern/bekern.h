#ifndef MLVM_BEKERN_H
#define MLVM_BEKERN_H

#include "modules.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Run a BEKERN kernel, with or without the "domainlet." prefix.
   Payload and options are borrowed objects; NULL is accepted for either.
   The caller owns the returned envelope and frees it with mlvm_k_free().
   Returns NULL for an unknown kernel, non-object arguments, or allocation failure. */
mlvm_k_value *mlvm_bekern_run(const char *name, const mlvm_k_value *payload,
                              const mlvm_k_value *options);

#ifdef __cplusplus
}
#endif

#endif
