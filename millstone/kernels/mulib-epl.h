/* Build a single safe ASCII text label command for EPL.
 * Define MULIB_IMPL_EPL in exactly one C translation unit.
 * See manual/mulib-epl.md for scope and ownership.
 */
#ifndef MULIB_EPL_H
#define MULIB_EPL_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_epl_label(const char *text,size_t n,char *out,size_t cap,size_t *used);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_EPL) && !defined(MULIB_EPL_IMPLEMENTED)
#define MULIB_EPL_IMPLEMENTED
int mulib_epl_label(const char *text,size_t n,char *out,size_t cap,size_t *used){
    const char pre[]="N\nA0,0,0,1,1,1,N,\"",post[]="\"\nP1\n";
    size_t a=sizeof pre-1,b=sizeof post-1;
    if(!text||!out||!used||cap<a+b+1||n>cap-a-b-1)return 0;
    for(size_t i=0;i<n;i++)if((unsigned char)text[i]<32||(unsigned char)text[i]>126||strchr("\"\\\\",text[i]))return 0;
    memcpy(out,pre,a);
    memcpy(out+a,text,n);
    memcpy(out+a+n,post,b+1);
    *used=a+n+b;
    return 1;
}
#endif
