/* Bounded literal argv lexer. No shell substitution, globbing or execution. */
#ifndef MULIB_SHEBANG_SPLIT_H
#define MULIB_SHEBANG_SPLIT_H
#include "detail/mulib-shebang-core.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Output pointers borrow caller scratch. Empty quoted arguments are preserved.
 * Single quotes are literal, backslash outside single quotes quotes next byte.
 * Invalid/unclosed quote, NUL or line break fail. Outputs only usable on OK. */
static inline int mulib_shebang_split(mulib_shebang_span s,char *buf,size_t cap,
 const char **argv,size_t slots,size_t *argc){
 if(!s.p||!buf||!argv||!slots||!argc)return MULIB_SBANG_INVALID;
 size_t i=0,w=0,k=0;
 while(i<s.n){
  while(i<s.n&&mulib_sbang_blank((unsigned char)s.p[i]))i++;
  if(i==s.n)break;
  if(k>=slots-1||w>=cap)return MULIB_SBANG_LIMIT;
  argv[k++]=buf+w;unsigned char quote=0;
  while(i<s.n){
   unsigned char c=(unsigned char)s.p[i++];
   if(!c||c=='\r'||c=='\n')return MULIB_SBANG_INVALID;
   if(!quote&&mulib_sbang_blank(c))break;
   if(c==quote){quote=0;continue;}
   if(!quote&&(c=='\''||c=='"')){quote=c;continue;}
   if(c=='\\'&&quote!='\''){
    if(i==s.n)return MULIB_SBANG_INVALID;
    c=(unsigned char)s.p[i++];if(!c||c=='\r'||c=='\n')return MULIB_SBANG_INVALID;
   }
   if(w>=cap-1)return MULIB_SBANG_LIMIT;
   buf[w++]=(char)c;
  }
  if(quote)return MULIB_SBANG_INVALID;
  buf[w++]=0;
 }
 argv[k]=NULL;*argc=k;return MULIB_SBANG_OK;
}
#ifdef __cplusplus
}
#endif
#endif
