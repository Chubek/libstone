/* Track maximum observed generation and sequence per fixed member.
 * Define MULIB_IMPL_VERSIONVECTOR in exactly one C translation unit.
 * See manual/mulib-versionvector.md for scope and ownership.
 */
#ifndef MULIB_VERSIONVECTOR_H
#define MULIB_VERSIONVECTOR_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t epoch,seq;} mulib_versionvector_version;
int mulib_versionvector_observe(mulib_versionvector_version *v,size_t n,size_t member,mulib_versionvector_version incoming);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VERSIONVECTOR) && !defined(MULIB_VERSIONVECTOR_IMPLEMENTED)
#define MULIB_VERSIONVECTOR_IMPLEMENTED
int mulib_versionvector_observe(mulib_versionvector_version *v,size_t n,size_t member,mulib_versionvector_version incoming){
    if(!v||member>=n||!incoming.epoch)return 0;
    if(incoming.epoch<v[member].epoch||(incoming.epoch==v[member].epoch&&incoming.seq<=v[member].seq))return 2;
    v[member]=incoming;
    return 1;
}
#endif
