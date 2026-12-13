/* Build: cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdfpage.c -lm -o demo */
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFPAGE
#include "mulib-pdfpage.h"
#include <assert.h>
#include <stdio.h>
int main(void){size_t pages[8]={0},count=0;assert(mulib_pdfpage_parse("1-3,5",8,pages,8,&count));printf("%zu selected pages:",count);for(size_t i=0;i<count;i++)printf(" %zu",pages[i]+1);printf("\n");return 0;}
