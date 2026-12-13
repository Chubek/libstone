/* Build: cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdfsignature.c -lm -o demo */
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFSIGNATURE
#include "mulib-pdfsignature.h"
#include <assert.h>
#include <stdio.h>
int main(void){mulib_typecore_buf_t out={0};size_t range[4];assert(mulib_pdfsignature_byte_range(4096,1024,512,range));assert(mulib_pdfsignature_field("Approval",7,36,36,216,108,&out));if(out.size)fwrite(out.data,1,out.size,stdout);printf("\n");mulib_typecore_free(&out);assert(mulib_pdfsignature_dictionary("adbe.pkcs7.detached","0000",range,&out));if(out.size)fwrite(out.data,1,out.size,stdout);printf("\n");mulib_typecore_free(&out);return 0;}
