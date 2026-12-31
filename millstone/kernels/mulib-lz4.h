/* LZ4 block decoder and literal-only block encoder.
 * See manual/mulib-lz4.md. C11, caller-owned buffers.
 */
#ifndef MULIB_LZ4_H
#define MULIB_LZ4_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_lz4_decode(const unsigned char *p,size_t n,unsigned char *o,size_t cap,size_t *used){
 if(!p||!o||!used)return 0;
 size_t i=0,k=0;while(i<n){unsigned t=p[i++];size_t l=t>>4,m=t&15;
 if(l==15){unsigned x;do{if(i==n)return 0;x=p[i++];if(l>SIZE_MAX-x)return 0;l+=x;}while(x==255);}
 if(l>n-i||l>cap-k)return 0;
 memcpy(o+k,p+i,l);k+=l;i+=l;if(i==n){*used=k;return 1;}
 if(n-i<2)return 0;
 size_t off=(size_t)p[i]+256u*p[i+1];i+=2;if(!off||off>k)return 0;
 if(m==15){unsigned x;do{if(i==n)return 0;x=p[i++];if(m>SIZE_MAX-x)return 0;m+=x;}while(x==255);}
 if(m>SIZE_MAX-4||m+4>cap-k)return 0;
 m+=4;for(size_t j=0;j<m;j++){o[k]=o[k-off];k++;}
 }return 0;
}
static inline int mulib_lz4_literal(const unsigned char *p,size_t n,unsigned char *o,size_t cap,size_t *used){
 if((n&&!p)||!o||!used||!cap)return 0;
 size_t extra=n>=15?(n-15)/255+1:0;if(extra>cap-1||n>cap-1-extra)return 0;
 size_t k=0;o[k++]=(unsigned char)((n<15?n:15)<<4);if(n>=15){size_t rem=n-15;while(rem>=255){o[k++]=255;rem-=255;}o[k++]=(unsigned char)rem;}
 if(n)memcpy(o+k,p,n);*used=k+n;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
