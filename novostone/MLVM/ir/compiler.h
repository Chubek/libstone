#ifndef MLVM_ILKERN_H
#define MLVM_ILKERN_H

#include "compiler_modules.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Execute a kernel from the shared MLVM catalog. Names can optionally have
 * the "domainlet." prefix used by the Python sources. payload and options
 * are borrowed objects (NULL means empty); options["operation"] selects an
 * operation, defaulting to the first advertised operation.
 *
 * The caller owns the returned MLVM result envelope. Unknown names, invalid
 * envelope arguments, and allocation failures return NULL. Advertised
 * operations without a native implementation return an error diagnostic.
 */
mlvm_k_value *mlvm_ilkern_run(const char *name, const mlvm_k_value *payload,
                             const mlvm_k_value *options);

#ifdef __cplusplus
}
#endif

#endif
