#define MULIB_IMPL_QRCODE
#include "mulib-qrcode.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
int main(void){static uint8_t g[MULIB_QR_MAX_MODULES],d[2953],o[7089];int n;size_t z;for(size_t i=0;i<sizeof d;i++)d[i]=(uint8_t)(i*19+3);for(int v=1;v<=40;v++)for(int l=0;l<4;l++){size_t len=(size_t)(mqr_capacity(v,l)-(v<10?2:3));assert(mulib_qr_encode(d,len,v,(mulib_qr_level)l,v%8,g,sizeof g,&n));assert(n==17+4*v);assert(mulib_qr_decode(g,n,o,sizeof o,&z)&&z==len&&!memcmp(d,o,z));g[n*n-1]^=1;assert(mulib_qr_decode(g,n,o,sizeof o,&z)&&z==len&&!memcmp(d,o,z));}assert(mulib_qr_encode(d,2953,0,MULIB_QR_L,-1,g,sizeof g,&n)&&n==177);assert(!mulib_qr_encode(d,2953,0,MULIB_QR_H,-1,g,sizeof g,&n));for(int e=1;e<=15;e++){uint8_t code[100];memcpy(code,d,70);mqr_rs(code,70,code+70,30);for(int j=0;j<e;j++)code[j*3]^=(uint8_t)(j+1);assert(mqr_correct(code,100,30)&&!memcmp(code,d,70));}assert(mulib_qr_encode((const uint8_t *)"HELLO",5,1,MULIB_QR_L,1,g,sizeof g,&n));uint32_t hash=UINT32_C(2166136261);for(int i=0;i<n*n;i++)hash=(hash^g[i])*UINT32_C(16777619);assert(hash==UINT32_C(0x6efb950b));puts("qrcode OK");return 0;}
