/* Build: cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdfsecurity.c -lm -o demo */
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFSECURITY
#include "mulib-pdfsecurity.h"
#include <assert.h>
#include <stdio.h>
int main(void){unsigned char owner[32]={0},user[32]={0};mulib_typecore_buf_t out={0};int32_t p=mulib_pdfsecurity_permissions(MULIB_PDFSECURITY_PRINT|MULIB_PDFSECURITY_COPY);assert(mulib_pdfsecurity_dictionary(3,128,p,owner,user,&out));if(out.size)fwrite(out.data,1,out.size,stdout);printf("\nprint allowed: %d\n",mulib_pdfsecurity_check(p,MULIB_PDFSECURITY_PRINT));mulib_typecore_free(&out);return 0;}
