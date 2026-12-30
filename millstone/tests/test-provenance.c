#define MULIB_IMPL_PROVENANCE
#include "mulib-provenance.h"
#include <assert.h>
int main(void) {
mulib_provenance_edge e[]={{0,1},{1,2},{2,0}};uint8_t m[4];assert(mulib_provenance_descendants(e,3,4,0,m)&&m[2]&&!m[3]);
return 0;
}
