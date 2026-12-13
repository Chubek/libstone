/* Build: cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdfimagefit.c -lm -o demo */
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFIMAGEFIT
#include "mulib-pdfimagefit.h"
#include <assert.h>
#include <stdio.h>
int main(void){mulib_pdfimagefit_box_t box;mulib_typecore_buf_t out={0};assert(mulib_pdfimagefit_page(595.28,841.89,56.69,1000,700,MULIB_PDFIMAGEFIT_CONTAIN,&box));assert(mulib_pdfimagefit_placement(&box,1,&out));printf("box %.2f %.2f %.2fx%.2f\n",box.x,box.y,box.width,box.height);if(out.size)fwrite(out.data,1,out.size,stdout);mulib_typecore_free(&out);return 0;}
