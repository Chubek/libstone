/* Build: cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdftextlayout.c -lm -o demo */
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFTEXTLAYOUT
#include "mulib-pdftextlayout.h"
#include <assert.h>
#include <stdio.h>
int main(void){mulib_pdftextlayout_span_t spans[]={{72,700,"Invoice"},{72,680,"Item"},{72+9.2*20,680,"Total"}};mulib_typecore_buf_t out={0};assert(mulib_pdftextlayout_monospace(spans,3,9.2,1.0,80,&out));if(out.size)fwrite(out.data,1,out.size,stdout);mulib_typecore_free(&out);return 0;}
