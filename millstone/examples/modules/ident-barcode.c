#define MULIB_IMPL_BARCODE
#include "mulib-barcode.h"
#include <stdio.h>
int main(void){uint8_t m[4096];size_t n;if(!mulib_barcode_encode(MULIB_BARCODE_EAN13,"400638133393",12,m,sizeof(m),&n))return 1;for(size_t i=0;i<n;i++)putchar(m[i]?'#':' ');putchar('\n');return 0;}
