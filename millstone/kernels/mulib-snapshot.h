/* Encode and validate versioned byte snapshots with a CRC32 integrity field.
 * Define MULIB_IMPL_SNAPSHOT in exactly one C translation unit.
 * See manual/mulib-snapshot.md for scope and ownership.
 */
#ifndef MULIB_SNAPSHOT_H
#define MULIB_SNAPSHOT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t revision;uint32_t length,crc;} mulib_snapshot_header;
uint32_t mulib_snapshot_crc(const uint8_t *p,size_t n);
int mulib_snapshot_make(uint64_t revision,const uint8_t *p,size_t n,mulib_snapshot_header *out);
int mulib_snapshot_valid(mulib_snapshot_header h,const uint8_t *p,size_t n);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_SNAPSHOT) && !defined(MULIB_SNAPSHOT_IMPLEMENTED)
#define MULIB_SNAPSHOT_IMPLEMENTED
uint32_t mulib_snapshot_crc(const uint8_t *p,size_t n){
    uint32_t c=UINT32_MAX;
    for(size_t i=0;i<n;i++){
        c^=p[i];
        for(int j=0;j<8;j++)c=(c>>1)^((0u-(c&1u))&0xedb88320u);
    }
    return ~c;
}
int mulib_snapshot_make(uint64_t revision,const uint8_t *p,size_t n,mulib_snapshot_header *out){
    if(!p||!out||n>UINT32_MAX)return 0;
    *out=(mulib_snapshot_header){
    revision,(uint32_t)n,mulib_snapshot_crc(p,n)}
    ;
    return 1;
}
int mulib_snapshot_valid(mulib_snapshot_header h,const uint8_t *p,size_t n){
    return p&&n==h.length&&mulib_snapshot_crc(p,n)==h.crc;
}
#endif
