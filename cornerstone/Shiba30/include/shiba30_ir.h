#ifndef SHIBA30_IR_H
#define SHIBA30_IR_H
#include "shiba30.h"
#include "shiba30_semantic.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A trusted IR adapter attaches annotations after it has structurally
 * verified all emitted instructions and edges. These are assertions by that
 * adapter, not proofs supplied or checked by the C ABI itself. The Shiba30
 * MLVM adapter, for example, independently parses and verifies MLVM before
 * calling this function. Ordinary sh_emit/sh_connect/AST edits invalidate
 * this mark. Copies are owned by the context until the next mutation/reset.
 * The semantic state is captured independently of the verification mark. */
typedef struct {
    const char *const *effects; /* explicit nonempty effect set */
    size_t effect_count;
    const char *synthetic_reason; /* required iff origin == SH_NONE */
} sh_ir_annotation;

int sh_ir_mark_verified(sh_context *, const char *contract,
                        const sh_ir_annotation *, size_t count);
/* NULL means no current structural verification assertion. */
const char *sh_ir_verification(const sh_context *);
/* Stable names for semantic states in serialized frontend products. */
const char *sh_semantic_state_name(sh_semantic_state);

#ifdef __cplusplus
}
#endif
#endif
