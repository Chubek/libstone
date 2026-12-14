#define MULIB_IMPL_BARCODE
#include "mulib-barcode.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
static void roundtrip(mulib_barcode_kind k,const char *in,const char *expected){uint8_t m[4096];char t[257];size_t n=0,p=0;assert(mulib_barcode_encode(k,in,strlen(in),m,sizeof(m),&n));assert(mulib_barcode_decode(k,m,n,t,sizeof(t),&p));assert(p==strlen(expected)&&!strcmp(t,expected));assert(!mulib_barcode_decode(k,m,n-1,t,sizeof(t),&p));assert(!mulib_barcode_encode(k,in,strlen(in),m,1,&n));}
int main(void){roundtrip(MULIB_BARCODE_EAN13,"400638133393","4006381333931");roundtrip(MULIB_BARCODE_EAN8,"5512345","55123457");roundtrip(MULIB_BARCODE_UPCA,"03600029145","036000291452");roundtrip(MULIB_BARCODE_CODE39,"ABC-123 /+%$","ABC-123 /+%$");roundtrip(MULIB_BARCODE_CODE128B,"Hello 123!","Hello 123!");roundtrip(MULIB_BARCODE_CODE128C,"001234567890","001234567890");uint8_t m[128];size_t n;assert(mulib_barcode_encode(MULIB_BARCODE_EAN13,"4006381333931",13,m,sizeof(m),&n)&&n==95);assert(!mulib_barcode_encode(MULIB_BARCODE_EAN13,"4006381333932",13,m,sizeof(m),&n));assert(mulib_barcode_encode(MULIB_BARCODE_CODE128B,"A",1,m,sizeof(m),&n));assert(n==46);m[0]=0;char out[8];assert(!mulib_barcode_decode(MULIB_BARCODE_CODE128B,m,n,out,sizeof(out),&n));puts("barcode OK");return 0;}
