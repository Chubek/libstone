#define MULIB_IMPL_GS1_DIGITAL_LINK
#include "mulib-gs1-digital-link.h"
#include <assert.h>
int main(void) {
const char u[]="https://example.test/01/09506000134352/10/A";char o[15];assert(mulib_gs1_digital_link_gtin(u,sizeof u-1,o)&&!strcmp(o,"09506000134352"));
return 0;
}
