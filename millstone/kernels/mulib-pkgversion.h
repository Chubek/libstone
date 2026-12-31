/* Compare epoch then mixed numeric/text package version segments.
 * See manual/mulib-pkgversion.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGVERSION_H
#define MULIB_PKGVERSION_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgversion_compare(uint64_t ea,const char *a,uint64_t eb,const char *b){
 if(ea!=eb)return ea<eb?-1:1;
 while(*a||*b){if(*a=='~'||*b=='~'){if(*a!='~')return 1;if(*b!='~')return -1;a++;b++;continue;}
 if(!*a||!*b)return *a?1:*b?-1:0;
 if(isdigit((unsigned char)*a)&&isdigit((unsigned char)*b)){while(*a=='0')a++;while(*b=='0')b++;size_t x=strspn(a,"0123456789"),y=strspn(b,"0123456789");if(x!=y)return x<y?-1:1;int c=memcmp(a,b,x);if(c)return c<0?-1:1;a+=x;b+=y;continue;}
 if((unsigned char)*a!=(unsigned char)*b)return (unsigned char)*a<(unsigned char)*b?-1:1;
 a++;b++;
 }return 0;
}
#ifdef __cplusplus
}
#endif
#endif
