/* Advance an ordered processing checkpoint using compare-and-set semantics.
 * Define MULIB_IMPL_CHECKPOINT in exactly one C translation unit.
 * See manual/mulib-checkpoint.md for scope and ownership.
 */
#ifndef MULIB_CHECKPOINT_H
#define MULIB_CHECKPOINT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_checkpoint_advance(uint64_t *value,uint64_t expected,uint64_t next);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_CHECKPOINT) && !defined(MULIB_CHECKPOINT_IMPLEMENTED)
#define MULIB_CHECKPOINT_IMPLEMENTED
int mulib_checkpoint_advance(uint64_t *value,uint64_t expected,uint64_t next){
    if(!value||*value!=expected||next<expected)return 0;
    *value=next;
    return 1;
}
#endif
