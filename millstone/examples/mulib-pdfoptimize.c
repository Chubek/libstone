/* Build: cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdfoptimize.c -lm -o demo */
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFOPTIMIZE
#include "mulib-pdfoptimize.h"
#include <assert.h>
#include <stdio.h>
int main(void){mulib_pdfoptimize_edge_t edges[]={{1,2},{2,3},{4,5}};unsigned char reachable[6]={0};size_t relocate[6]={0},kept=0;assert(mulib_pdfoptimize_reachable(5,edges,3,1,reachable,6));assert(mulib_pdfoptimize_relocate(5,reachable,relocate,6,&kept));printf("kept %zu of 5 objects:",kept);for(size_t i=1;i<=5;i++)printf(" %zu->%zu",i,relocate[i]);printf("\n");return 0;}
