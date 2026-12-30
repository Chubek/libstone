#define MULIB_IMPL_VERSIONVECTOR
#include "mulib-versionvector.h"
#include <assert.h>
int main(void) {
mulib_versionvector_version v[1]={{1,5}};assert(mulib_versionvector_observe(v,1,0,(mulib_versionvector_version){1,4})==2);assert(mulib_versionvector_observe(v,1,0,(mulib_versionvector_version){2,1})==1);
return 0;
}
