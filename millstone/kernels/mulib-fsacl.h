/* Evaluate an owner/group/other permission triple with optional group mask.
 * See manual/mulib-fsacl.md. C11, caller-owned buffers.
 */
#ifndef MULIB_FSACL_H
#define MULIB_FSACL_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_fsacl(unsigned owner,unsigned group,unsigned other,unsigned mask,int is_owner,int in_group,unsigned requested) {
if((owner|group|other|mask|requested)>7)return 0;
 unsigned allowed=is_owner?owner:in_group?(group&mask):other;return (allowed&requested)==requested;
}
#ifdef __cplusplus
}
#endif
#endif
