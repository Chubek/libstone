#ifndef MLVM_TRANSFORM_POLICIES_H
#define MLVM_TRANSFORM_POLICIES_H

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* These are the source's opcode sets, not a general IR effect model. */
static inline int mlvm_transform_op_in(const char *op, const char *const *ops)
{
    size_t i;
    if (!op) return 0;
    for (i = 0; ops[i]; ++i) if (!strcmp(op, ops[i])) return 1;
    return 0;
}

static inline int mlvm_transform_licm_has_side_effects(const char *op)
{
    static const char *const ops[] = {
        "store", "call", "invoke", "syscall", "fence", "atomic_rmw", "free", NULL
    };
    return mlvm_transform_op_in(op, ops) || (op && !strncmp(op, "store_", 6));
}

static inline int mlvm_transform_licm_safe(const char *op, const char *src2,
                                           int pure_arithmetic)
{
    static const char *const safe[] = {
        "add", "sub", "mul", "neg", "and", "or", "xor", "not",
        "shl", "shr", "sar", "eq", "ne", "lt", "le", "gt", "ge",
        "mov", "copy", "const", NULL
    };
    static const char *const divs[] = {"div", "mod", "sdiv", "udiv", "srem", "urem", NULL};
    char *end;
    double n;
    if (mlvm_transform_op_in(op, safe)) return 1;
    if (!pure_arithmetic || !src2 || !*src2 || !mlvm_transform_op_in(op, divs)) return 0;
    /* is_const accepts prefixes, otherwise float syntax. lstrip is a character
       set in Python, rather than a single prefix removal. */
    if (*src2 == '#' || *src2 == '$' || !strncmp(src2, "%c_", 3))
        src2 += strspn(src2, "#$%c_");
    n = strtod(src2, &end);
    if (end == src2) return 0;
    while (*end == ' ' || *end == '\t' || *end == '\n' || *end == '\r' || *end == '\f' || *end == '\v') ++end;
    return !*end && n != 0.0;
}

typedef struct {
    int max_callee_size, max_depth, budget, spent;
    double bonus_leaf;
} mlvm_transform_inline_size_policy;

static inline mlvm_transform_inline_size_policy mlvm_transform_inline_size_default(void)
{
    mlvm_transform_inline_size_policy p = {40, 5, 8000, 0, 2.0};
    return p;
}

/* The caller records pending cost by call site, then commits only on success,
 * matching SizePolicy's separate should_inline/on_inlined callbacks. */
static inline int mlvm_transform_inline_size_accept(const mlvm_transform_inline_size_policy *p,
                                                     int depth, int recursive,
                                                     int leaf, int cost)
{
    if (!p || depth >= p->max_depth || recursive) return 0;
    if ((double)cost > (double)p->max_callee_size * (leaf ? p->bonus_leaf : 1.0)) return 0;
    return (long long)p->spent + cost <= p->budget;
}

static inline int mlvm_transform_inline_guard_accept(int depth, int max_depth,
                                                      int active, int recursive)
{
    return depth < max_depth && !active && !recursive;
}

#endif
