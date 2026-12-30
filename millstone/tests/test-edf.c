#define MULIB_IMPL_EDF
#include "mulib-edf.h"
#include <assert.h>
int main(void) {
mulib_edf_task t[]={{1,8,2,1},{2,4,1,1}};size_t k;assert(mulib_edf_choose(t,2,&k)&&k==1);t[1].ready=0;assert(mulib_edf_choose(t,2,&k)&&k==0);
return 0;
}
