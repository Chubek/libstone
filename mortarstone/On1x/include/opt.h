#ifndef SYSML_OPT_H
#define SYSML_OPT_H
#include "sysml.h"

/* Optional, in-place literal folding. Call only on a diagnostic-free AST.
 * Preserves spans/types and evaluation order; leaves trapping operations in
 * place. Returns the number of replacements. Not enabled by the CLI.
 * Like the evaluator, uses GCC/Clang checked-arithmetic builtins. */
size_t opt_fold_literals(Expr *expr);
#endif
