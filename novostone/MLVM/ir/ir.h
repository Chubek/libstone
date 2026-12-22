#ifndef MLVM_IR_H
#define MLVM_IR_H

#include "../kernel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Immutable native IR. Release using mlvm_ir_free(). */
typedef struct mlvm_ir_module mlvm_ir_module;

/* The level is immutable for the lifetime of a handle. INVALID is returned
 * for a NULL handle. Lowering creates a new handle, leaving its input intact. */
typedef enum {
    MLVM_IR_INVALID = 0,
    MLVM_IR_AST,
    MLVM_IR_SEMANTIC,
    MLVM_IR_BYTECODE
} mlvm_ir_level;

mlvm_ir_level mlvm_ir_get_level(const mlvm_ir_module *module);

/*
 * Return an owned {status, operation, value, diagnostics} object. NULL means
 * the call could not construct a result. Release it using mlvm_k_free().
 *
 * Operations:
 *   list_dialects  List built-in dialects, versions and lowering edges.
 *   parse         {source, source_name?, check_types?} -> CCAMR AST.
 *   lower         AST -> semantic IR; semantic IR -> bytecode.
 *   verify        Verify input at its current level.
 *   project       Inspect input in MLVM records without changing the IR.
 *   serialize     Semantic IR -> {format:"ccamr-ir", encoding:"hex", bytes}.
 *   deserialize   That record -> verified semantic IR.
 *   execute       Run verified bytecode in a fresh CCAMR state; return a typed
 *                 scalar record {type, value, encoding?} for the first Lua
 *                 result. Byte strings containing NUL are encoded as "hex";
 *                 infinities and NaN use "text" encoding. Object results
 *                 produce an error.
 *
 * Only parse, lower and deserialize produce handles. For those operations
 * output must point to a NULL handle; it is assigned only on success. Inputs
 * are borrowed. Pass NULL for unused arguments. No arguments are retained.
 * Serialized IR is the interchange format; projections are for inspection.
 * AST projections carry CCAMR S-expressions with spans. Semantic instruction
 * operands carry roles and signed values. Bytecode instruction words are raw
 * unsigned a, b, c, d, aux fields in CCAMR opcode order.
 * Execution uses CCAMR's default limits and host capabilities and is not a
 * security boundary.
 */
mlvm_k_value *mlvm_ir_run(const char *operation, const mlvm_ir_module *input,
                        const mlvm_k_value *payload, mlvm_ir_module **output);

void mlvm_ir_free(mlvm_ir_module *module);

#ifdef __cplusplus
}
#endif

#endif
