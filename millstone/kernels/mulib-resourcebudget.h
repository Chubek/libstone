/** @file mulib-resourcebudget.h
 * @brief Checked CPU-slot, RAM and scratch reservations. Serialize mutations externally.
 * Define MULIB_IMPL_RESOURCEBUDGET in exactly one C translation unit.
 * See manual/remotecc-kernels.md for contracts and composition.
 */
#ifndef MULIB_RESOURCEBUDGET_H
#define MULIB_RESOURCEBUDGET_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_resource_amount { uint32_t slots; uint64_t memory, scratch; } mulib_resource_amount;
typedef struct mulib_resourcebudget { mulib_resource_amount limit, used; } mulib_resourcebudget;
int mulib_resourcebudget_init(mulib_resourcebudget *, mulib_resource_amount);
int mulib_resourcebudget_fits(const mulib_resourcebudget *, mulib_resource_amount);
int mulib_resourcebudget_take(mulib_resourcebudget *, mulib_resource_amount);
int mulib_resourcebudget_release(mulib_resourcebudget *, mulib_resource_amount);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_RESOURCEBUDGET) && !defined(MULIB_RESOURCEBUDGET_IMPLEMENTED)
#define MULIB_RESOURCEBUDGET_IMPLEMENTED
#include <errno.h>
#include <string.h>

int mulib_resourcebudget_init(mulib_resourcebudget *b, mulib_resource_amount limit) {
    if (!b || !limit.slots) return -EINVAL;
    memset(b,0,sizeof *b); b->limit=limit; return 0;
}
int mulib_resourcebudget_fits(const mulib_resourcebudget *b, mulib_resource_amount a) {
    return b && a.slots && b->used.slots<=b->limit.slots &&
        b->used.memory<=b->limit.memory && b->used.scratch<=b->limit.scratch &&
        a.slots<=b->limit.slots-b->used.slots &&
        a.memory<=b->limit.memory-b->used.memory &&
        a.scratch<=b->limit.scratch-b->used.scratch;
}
int mulib_resourcebudget_take(mulib_resourcebudget *b, mulib_resource_amount a) {
    if (!b || !a.slots) return -EINVAL;
    if (!mulib_resourcebudget_fits(b,a)) return -EAGAIN;
    b->used.slots+=a.slots; b->used.memory+=a.memory; b->used.scratch+=a.scratch; return 0;
}
int mulib_resourcebudget_release(mulib_resourcebudget *b, mulib_resource_amount a) {
    if (!b || !a.slots || a.slots>b->used.slots || a.memory>b->used.memory || a.scratch>b->used.scratch) return -EINVAL;
    b->used.slots-=a.slots; b->used.memory-=a.memory; b->used.scratch-=a.scratch; return 0;
}
#endif
