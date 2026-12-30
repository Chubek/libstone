#define MULIB_IMPL_DATAMATRIX
#include "mulib-datamatrix.h"
#include <assert.h>
int main(void) {
uint8_t o[8];assert(mulib_datamatrix_codewords((const uint8_t*)"123456",6,o)&&o[0]==142&&o[1]==164&&o[2]==186);assert(!mulib_datamatrix_codewords((const uint8_t*)"abcd",4,o));
return 0;
}
