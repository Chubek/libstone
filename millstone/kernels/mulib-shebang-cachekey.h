/* Domain-separated content-addressed execution/compilation key. */
#ifndef MULIB_SHEBANG_CACHEKEY_H
#define MULIB_SHEBANG_CACHEKEY_H
#include "mulib-sha.h"
#include "detail/mulib-shebang-core.h"
#ifdef __cplusplus
extern "C" {
#endif
static inline int mulib_shebang_hash_field_(mulib_sha_ctx *s,const void *p,size_t n){
 unsigned char len[8];uint64_t z=(uint64_t)n;
 if((size_t)z!=n||(!p&&n))return 0;
 for(unsigned i=0;i<8;i++){len[i]=(unsigned char)z;z>>=8;}
 return mulib_sha_update(s,len,8)&&mulib_sha_update(s,p,n);
}
/* Include exact script bytes, verified backend identity, canonical target,
 * compiler/configuration policy bytes and argv/env as distinct counted
 * sequences. Caller controls whether secrets can enter persistent keys. */
static inline int mulib_shebang_cachekey(const void *source,size_t bytes,const unsigned char backend_digest[32],
 const char *target,const void *config,size_t config_bytes,const char *const *argv,size_t argc,
 const char *const *env,size_t envc,unsigned char out[32]){
 if(!backend_digest||!target||!*target||!out||(!argv&&argc)||(!env&&envc))return MULIB_SBANG_INVALID;
 mulib_sha_ctx h;static const char domain[]="MULIB-SHEBANG-CACHE-V1";
 if(!mulib_sha_init(&h,MULIB_SHA256)||!mulib_shebang_hash_field_(&h,domain,sizeof domain-1)||
    !mulib_shebang_hash_field_(&h,source,bytes)||!mulib_shebang_hash_field_(&h,backend_digest,32)||
    !mulib_shebang_hash_field_(&h,target,strlen(target))||!mulib_shebang_hash_field_(&h,config,config_bytes))return MULIB_SBANG_INVALID;
 for(unsigned pass=0;pass<2;pass++){
  const char *const *a=pass?env:argv;size_t n=pass?envc:argc;unsigned char count[8];uint64_t x=(uint64_t)n;
  if((size_t)x!=n)return MULIB_SBANG_INVALID;
  for(unsigned i=0;i<8;i++){count[i]=(unsigned char)x;x>>=8;}
  if(!mulib_sha_update(&h,count,sizeof count))return MULIB_SBANG_INVALID;
  for(size_t i=0;i<n;i++)if(!a[i]||!mulib_shebang_hash_field_(&h,a[i],strlen(a[i])))return MULIB_SBANG_INVALID;
 }
 return mulib_sha_final(&h,out,32)?0:MULIB_SBANG_INVALID;
}
#ifdef __cplusplus
}
#endif
#endif
