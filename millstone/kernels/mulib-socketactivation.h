/* Validate inherited activation descriptor numbering and process identity.
 * See manual/mulib-socketactivation.md. C11, caller-owned buffers.
 */
#ifndef MULIB_SOCKETACTIVATION_H
#define MULIB_SOCKETACTIVATION_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_socketactivation(uint64_t expected_pid,uint64_t listen_pid,size_t descriptors,size_t capacity,int *fds) {
if(!fds||!expected_pid||expected_pid!=listen_pid||descriptors>capacity||descriptors>(size_t)INT_MAX-3)return 0;for(size_t i=0;i<descriptors;i++)fds[i]=(int)i+3;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
