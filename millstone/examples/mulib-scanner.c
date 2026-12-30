#define MULIB_IMPL_SCANNER
#include "mulib-scanner.h"
#include <assert.h>
int main(void) {
char o[16];size_t n;assert(mulib_scanner_normalize("123\r\n",5,o,16,&n)&&n==3&&!strcmp(o,"123"));
return 0;
}
