/* Explicit environment construction (no inherited environment by default). */
#ifndef MULIB_SHEBANG_ENV_H
#define MULIB_SHEBANG_ENV_H
#include "mulib-shebang-header.h"
#ifdef __cplusplus
extern "C" {
#endif
static inline int mulib_shebang_env_allowed_(mulib_shebang_span name,const char *const *allow,size_t n){
 for(size_t i=0;i<n;i++)if(mulib_sbang_eq(name,allow[i]))return 1;
 return 0;
}
/* Trusted base NAME=value entries and exact allowlist for header overrides.
 * No ambient environment lookup. Duplicate base keys rejected. A header may
 * replace a base value only if allowlisted. All output points into scratch. */
static inline int mulib_shebang_make_env(const mulib_shebang_header *h,const char *const *base,size_t nb,
 const char *const *allow,size_t na,char *scratch,size_t cap,const char **out,size_t slots,size_t *count){
 if(!h||(!base&&nb)||(!allow&&na)||!scratch||!out||!slots||!count||
    nb>slots-1||h->env_count>MULIB_SHEBANG_MAX_ENV)return MULIB_SBANG_INVALID;
 size_t k=0,w=0;
 for(size_t i=0;i<nb;i++){
  if(!base[i])return MULIB_SBANG_INVALID;
  const char *eq=strchr(base[i],'=');if(!eq)return MULIB_SBANG_INVALID;
  mulib_shebang_span name={base[i],(size_t)(eq-base[i])};
  if(!mulib_sbang_envname(name))return MULIB_SBANG_INVALID;
  for(size_t j=0;j<k;j++){const char *q=strchr(out[j],'=');if((size_t)(q-out[j])==name.n&&!memcmp(out[j],name.p,name.n))return MULIB_SBANG_INVALID;}
  size_t len=strlen(base[i]);if(len>=cap-w)return MULIB_SBANG_LIMIT;
  out[k++]=scratch+w;memcpy(scratch+w,base[i],len+1);w+=len+1;
 }
 for(size_t i=0;i<h->env_count;i++){
  mulib_shebang_span name=h->env[i].name,val=h->env[i].value;
  if(!mulib_sbang_envname(name)||!val.p||memchr(val.p,0,val.n))return MULIB_SBANG_INVALID;
  if(!mulib_shebang_env_allowed_(name,allow,na))return MULIB_SBANG_DENIED;
  size_t pos=k;
  for(size_t j=0;j<k;j++){const char *q=strchr(out[j],'=');if((size_t)(q-out[j])==name.n&&!memcmp(out[j],name.p,name.n)){pos=j;break;}}
  if(pos==k&&k==slots-1)return MULIB_SBANG_LIMIT;
  if(name.n>=cap-w||cap-w-name.n<2||val.n>cap-w-name.n-2)return MULIB_SBANG_LIMIT;
  out[pos]=scratch+w;memcpy(scratch+w,name.p,name.n);w+=name.n;scratch[w++]='=';
  memcpy(scratch+w,val.p,val.n);w+=val.n;scratch[w++]=0;
  if(pos==k)k++;
 }
 out[k]=NULL;*count=k;return 0;
}
#ifdef __cplusplus
}
#endif
#endif
