/* Parse versioned declarative executable headers without executing code.
 * The default language starts #%EXEC 1 and terminates #%END. */
#ifndef MULIB_SHEBANG_HEADER_H
#define MULIB_SHEBANG_HEADER_H
#include "detail/mulib-shebang-core.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum {MULIB_SBANG_INTERPRET=0,MULIB_SBANG_AOT=1,MULIB_SBANG_JIT=2} mulib_shebang_mode;
typedef struct {mulib_shebang_span name,value;} mulib_shebang_env_request;
typedef struct {
 mulib_shebang_span runtime,version,args;
 mulib_shebang_env_request env[MULIB_SHEBANG_MAX_ENV];size_t env_count,body_offset;
 mulib_shebang_mode mode;
 uint64_t memory_bytes,cpu_seconds,wall_ms;
 unsigned deny_network,cache;
} mulib_shebang_header;
/* Host-selected syntax supports alternate literal begin/end markers and
 * prefix. Markers are complete lines, prefix identifies directive lines. */
typedef struct {const char *begin,*end,*prefix;} mulib_shebang_syntax;
static inline int mulib_shebang_line_(const char *p,size_t n,size_t *at,mulib_shebang_span *line){
 size_t i=*at,j=i;
 while(j<n&&p[j]!='\n'){unsigned char c=(unsigned char)p[j];if(!c||(c<32&&c!='\t'&&c!='\r')||c==127)return 0;j++;}
 if(j==n)return 0;
 size_t z=j-i;if(z&&p[i+z-1]=='\r')z--;
 if(memchr(p+i,'\r',z))return 0;
 line->p=p+i;line->n=z;*at=j+1;return 1;
}
static inline int mulib_shebang_parse_custom(const void *data,size_t n,const mulib_shebang_syntax *syntax,mulib_shebang_header *out){
 if(!data||!syntax||!syntax->begin||!*syntax->begin||!syntax->end||!*syntax->end||
   !syntax->prefix||!*syntax->prefix||!out||!strcmp(syntax->begin,syntax->end))return MULIB_SBANG_INVALID;
 const char *p=(const char *)data;size_t lim=n<MULIB_SHEBANG_HEADER_LIMIT?n:MULIB_SHEBANG_HEADER_LIMIT,at=0;
 mulib_shebang_span l;mulib_shebang_header h;memset(&h,0,sizeof h);unsigned fields=0;
 if(!mulib_shebang_line_(p,lim,&at,&l))return n>=lim&&lim==MULIB_SHEBANG_HEADER_LIMIT?MULIB_SBANG_LIMIT:MULIB_SBANG_INVALID;
 if(!mulib_sbang_eq(l,syntax->begin))return MULIB_SBANG_NOMATCH;
 size_t prefix=strlen(syntax->prefix);
 while(at<lim){
  if(!mulib_shebang_line_(p,lim,&at,&l))return lim==MULIB_SHEBANG_HEADER_LIMIT?MULIB_SBANG_LIMIT:MULIB_SBANG_INVALID;
  if(mulib_sbang_eq(l,syntax->end)){if(!(fields&1))return MULIB_SBANG_INVALID;h.body_offset=at;*out=h;return MULIB_SBANG_OK;}
  if(l.n<prefix||memcmp(l.p,syntax->prefix,prefix))return MULIB_SBANG_INVALID;
  l.p+=prefix;l.n-=prefix;l=mulib_sbang_trim(l);
  if(!l.n)continue;
  const char *colon=(const char *)memchr(l.p,':',l.n);
  if(!colon)return MULIB_SBANG_INVALID;
  mulib_shebang_span key={l.p,(size_t)(colon-l.p)},value={colon+1,l.n-(size_t)(colon-l.p)-1};
  key=mulib_sbang_trim(key);value=mulib_sbang_trim(value);
  unsigned bit=0;
  if(mulib_sbang_eq(key,"runtime")){bit=1;if(!mulib_sbang_name(value))return MULIB_SBANG_INVALID;h.runtime=value;}
  else if(mulib_sbang_eq(key,"version")){bit=2;if(!value.n||value.n>256)return MULIB_SBANG_INVALID;h.version=value;}
  else if(mulib_sbang_eq(key,"args")){bit=4;h.args=value;}
  else if(mulib_sbang_eq(key,"mode")){bit=8;
   if(mulib_sbang_eq(value,"interpret"))h.mode=MULIB_SBANG_INTERPRET;
   else if(mulib_sbang_eq(value,"aot"))h.mode=MULIB_SBANG_AOT;
   else if(mulib_sbang_eq(value,"jit"))h.mode=MULIB_SBANG_JIT;
   else return MULIB_SBANG_INVALID;
  }else if(mulib_sbang_eq(key,"memory-bytes")){bit=16;if(!mulib_sbang_u64(value,&h.memory_bytes)||!h.memory_bytes)return MULIB_SBANG_INVALID;}
  else if(mulib_sbang_eq(key,"cpu-seconds")){bit=32;if(!mulib_sbang_u64(value,&h.cpu_seconds)||!h.cpu_seconds)return MULIB_SBANG_INVALID;}
  else if(mulib_sbang_eq(key,"wall-ms")){bit=64;if(!mulib_sbang_u64(value,&h.wall_ms)||!h.wall_ms)return MULIB_SBANG_INVALID;}
  else if(mulib_sbang_eq(key,"network")){bit=128;if(mulib_sbang_eq(value,"deny"))h.deny_network=1;else if(!mulib_sbang_eq(value,"allow"))return MULIB_SBANG_INVALID;}
  else if(mulib_sbang_eq(key,"cache")){bit=256;if(mulib_sbang_eq(value,"content-addressed"))h.cache=1;else if(!mulib_sbang_eq(value,"off"))return MULIB_SBANG_INVALID;}
  else if(key.n>4&&!memcmp(key.p,"env.",4)){
   mulib_shebang_span name={key.p+4,key.n-4};
   if(!mulib_sbang_envname(name))return MULIB_SBANG_INVALID;
   if(h.env_count==MULIB_SHEBANG_MAX_ENV)return MULIB_SBANG_LIMIT;
   for(size_t i=0;i<h.env_count;i++)if(h.env[i].name.n==name.n&&!memcmp(h.env[i].name.p,name.p,name.n))return MULIB_SBANG_INVALID;
   h.env[h.env_count].name=name;h.env[h.env_count++].value=value;continue;
  }else return MULIB_SBANG_INVALID;
  if(fields&bit)return MULIB_SBANG_INVALID;
  fields|=bit;
 }
 return lim==MULIB_SHEBANG_HEADER_LIMIT?MULIB_SBANG_LIMIT:MULIB_SBANG_INVALID;
}
static inline int mulib_shebang_parse_header(const void *data,size_t n,mulib_shebang_header *out){
 const mulib_shebang_syntax syntax={"#%EXEC 1","#%END","#"};
 return mulib_shebang_parse_custom(data,n,&syntax,out);
}
#ifdef __cplusplus
}
#endif
#endif
