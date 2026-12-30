/* Build a single safe ASCII text label command for ZPL.
 * Define MULIB_IMPL_ZPL in exactly one C translation unit.
 * See manual/mulib-zpl.md for scope and ownership.
 */
#ifndef MULIB_ZPL_H
#define MULIB_ZPL_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_zpl_label(const char *text,size_t n,char *out,size_t cap,size_t *used);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_ZPL) && !defined(MULIB_ZPL_IMPLEMENTED)
#define MULIB_ZPL_IMPLEMENTED
int mulib_zpl_label(const char *text,size_t n,char *out,size_t cap,size_t *used){
    const char pre[]="^XA^FO0,0^A0N,30,30^FD",post[]="^FS^XZ";
    size_t a=sizeof pre-1,b=sizeof post-1;
    if(!text||!out||!used||cap<a+b+1||n>cap-a-b-1)return 0;
    for(size_t i=0;i<n;i++)if((unsigned char)text[i]<32||(unsigned char)text[i]>126||strchr("^~",text[i]))return 0;
    memcpy(out,pre,a);
    memcpy(out+a,text,n);
    memcpy(out+a+n,post,b+1);
    *used=a+n+b;
    return 1;
}
#endif
