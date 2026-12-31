#ifndef MULIB_SHEBANG_CORE_H
#define MULIB_SHEBANG_CORE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#define MULIB_SHEBANG_HEADER_LIMIT 8192u
#define MULIB_SHEBANG_MAX_ARGS 32u
#define MULIB_SHEBANG_MAX_ENV 32u
typedef struct {const char *p;size_t n;} mulib_shebang_span;
enum {MULIB_SBANG_OK=0,MULIB_SBANG_INVALID=-1,MULIB_SBANG_LIMIT=-2,
 MULIB_SBANG_NOMATCH=-3,MULIB_SBANG_DENIED=-4,MULIB_SBANG_UNSUPPORTED=-5,
 MULIB_SBANG_IO=-6,MULIB_SBANG_AMBIGUOUS=-7};
static inline int mulib_sbang_eq(mulib_shebang_span x,const char *s){
 return s&&x.p&&x.n==strlen(s)&&!memcmp(x.p,s,x.n);
}
static inline int mulib_sbang_blank(unsigned char ch){return ch==' '||ch=='\t';}
static inline mulib_shebang_span mulib_sbang_trim(mulib_shebang_span s){
 while(s.n&&mulib_sbang_blank((unsigned char)s.p[0])){s.p++;s.n--;}
 while(s.n&&mulib_sbang_blank((unsigned char)s.p[s.n-1]))s.n--;
 return s;
}
static inline int mulib_sbang_alpha(unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z');}
static inline int mulib_sbang_digit(unsigned char c){return c>='0'&&c<='9';}
static inline int mulib_sbang_name(mulib_shebang_span s){
 if(!s.p||!s.n||s.n>128)return 0;
 for(size_t i=0;i<s.n;i++){unsigned char c=(unsigned char)s.p[i];if(!mulib_sbang_alpha(c)&&!mulib_sbang_digit(c)&&c!='_'&&c!='-'&&c!='.')return 0;}
 return s.p[0]!='.'&&s.p[0]!='-';
}
static inline int mulib_sbang_envname(mulib_shebang_span s){
 if(!s.p||!s.n||s.n>128||(!mulib_sbang_alpha((unsigned char)s.p[0])&&s.p[0]!='_'))return 0;
 for(size_t i=1;i<s.n;i++)if(!mulib_sbang_alpha((unsigned char)s.p[i])&&!mulib_sbang_digit((unsigned char)s.p[i])&&s.p[i]!='_')return 0;
 return 1;
}
static inline int mulib_sbang_copy(mulib_shebang_span s,char *out,size_t cap){
 if(!s.p||!out||s.n>=cap||memchr(s.p,0,s.n))return MULIB_SBANG_INVALID;
 memcpy(out,s.p,s.n);out[s.n]=0;return MULIB_SBANG_OK;
}
static inline int mulib_sbang_u64(mulib_shebang_span s,uint64_t *out){
 if(!s.p||!s.n||!out)return 0;
 uint64_t v=0;
 for(size_t i=0;i<s.n;i++){unsigned char c=(unsigned char)s.p[i];if(!mulib_sbang_digit(c)||v>(UINT64_MAX-(c-'0'))/10)return 0;v=v*10+(c-'0');}
 *out=v;return 1;
}
static inline int mulib_sbang_abspath(const char *s){
 if(!s||s[0]!='/'||!s[1])return 0;
 for(const unsigned char *p=(const unsigned char *)s;*p;p++)if(*p<32||*p==127)return 0;
 return 1;
}
#endif
