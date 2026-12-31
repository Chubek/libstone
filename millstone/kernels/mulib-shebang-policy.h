/* Fail-closed capability and resource-policy negotiation. */
#ifndef MULIB_SHEBANG_POLICY_H
#define MULIB_SHEBANG_POLICY_H
#include "mulib-shebang-header.h"
#ifdef __cplusplus
extern "C" {
#endif
enum {MULIB_SBANG_ENFORCE_MEMORY=1u,MULIB_SBANG_ENFORCE_CPU=2u,MULIB_SBANG_ENFORCE_WALL=4u,MULIB_SBANG_ENFORCE_NETWORK=8u};
typedef int (*mulib_shebang_arg_policy)(void *,const char *const *,size_t);
typedef struct {
 uint64_t max_memory_bytes,max_cpu_seconds,max_wall_ms;
 unsigned modes,backend_enforcement,require_network_denied,allow_network,allow_cache;
 mulib_shebang_arg_policy allow_args;void *arg_context;
} mulib_shebang_policy;
typedef struct {uint64_t memory_bytes,cpu_seconds,wall_ms;unsigned required;} mulib_shebang_limits;
/* Zero host max means unlimited, a positive host cap is enforced even if
 * the script omits the corresponding field. No false claim of sandboxing:
 * backend_enforcement is asserted by the trusted embedding backend. */
static inline uint64_t mulib_sbang_cap(uint64_t request,uint64_t cap){
 return !request?cap:!cap?request:request<cap?request:cap;
}
static inline int mulib_shebang_check_policy(const mulib_shebang_header *h,const mulib_shebang_policy *p,mulib_shebang_limits *out){
 if(!h||!p||!out||(unsigned)h->mode>2||p->modes&~7u||p->backend_enforcement&~15u)return MULIB_SBANG_INVALID;
 if(!(p->modes&(1u<<h->mode))||(h->cache&&!p->allow_cache))return MULIB_SBANG_DENIED;
 mulib_shebang_limits l={mulib_sbang_cap(h->memory_bytes,p->max_memory_bytes),
  mulib_sbang_cap(h->cpu_seconds,p->max_cpu_seconds),mulib_sbang_cap(h->wall_ms,p->max_wall_ms),0};
 if(l.memory_bytes)l.required|=MULIB_SBANG_ENFORCE_MEMORY;
 if(l.cpu_seconds)l.required|=MULIB_SBANG_ENFORCE_CPU;
 if(l.wall_ms)l.required|=MULIB_SBANG_ENFORCE_WALL;
 if(h->deny_network||p->require_network_denied||!p->allow_network)l.required|=MULIB_SBANG_ENFORCE_NETWORK;
 if(l.required&~p->backend_enforcement)return MULIB_SBANG_UNSUPPORTED;
 *out=l;return 0;
}
#ifdef __cplusplus
}
#endif
#endif
