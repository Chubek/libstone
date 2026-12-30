/* Build ESC/POS initialize, text and optional full-cut command stream.
 * Define MULIB_IMPL_ESCPOS in exactly one C translation unit.
 * See manual/mulib-escpos.md for scope and ownership.
 */
#ifndef MULIB_ESCPOS_H
#define MULIB_ESCPOS_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_escpos_receipt(const uint8_t *text,size_t n,int cut,uint8_t *out,size_t cap,size_t *used);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_ESCPOS) && !defined(MULIB_ESCPOS_IMPLEMENTED)
#define MULIB_ESCPOS_IMPLEMENTED
int mulib_escpos_receipt(const uint8_t *text,size_t n,int cut,uint8_t *out,size_t cap,size_t *used){
    if(!text||!out||!used||cap<3u+(cut?3u:0u)||n>cap-3u-(cut?3u:0u))return 0;
    for(size_t i=0;i<n;i++)if(text[i]!='\n'&&(text[i]<32||text[i]==127))return 0;
    size_t k=0;
    out[k++]=0x1b;
    out[k++]='@';
    memcpy(out+k,text,n);
    k+=n;
    out[k++]='\n';
    if(cut){
        out[k++]=0x1d;
        out[k++]='V';
        out[k++]=0;
    }
    *used=k;
    return 1;
}
#endif
