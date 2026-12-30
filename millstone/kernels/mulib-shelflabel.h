/* Track monotonic label price revision and matching acknowledgements.
 * Define MULIB_IMPL_SHELFLABEL in exactly one C translation unit.
 * See manual/mulib-shelflabel.md for scope and ownership.
 */
#ifndef MULIB_SHELFLABEL_H
#define MULIB_SHELFLABEL_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t desired,ack;uint32_t minor;} mulib_shelflabel_state;
int mulib_shelflabel_update(mulib_shelflabel_state *s,uint64_t version,uint32_t minor);
int mulib_shelflabel_ack(mulib_shelflabel_state *s,uint64_t version);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_SHELFLABEL) && !defined(MULIB_SHELFLABEL_IMPLEMENTED)
#define MULIB_SHELFLABEL_IMPLEMENTED
int mulib_shelflabel_update(mulib_shelflabel_state *s,uint64_t version,uint32_t minor){
    if(!s||version<=s->desired)return 0;
    s->desired=version;
    s->minor=minor;
    return 1;
}
int mulib_shelflabel_ack(mulib_shelflabel_state *s,uint64_t version){
    if(!s||version!=s->desired||!version)return 0;
    s->ack=version;
    return 1;
}
#endif
