#include "mulib-elfinterp.h"
#include <assert.h>
int main(void) {
unsigned char p[128]={0x7f,'E','L','F',2,1,1};p[32]=64;p[54]=56;p[56]=1;p[64]=3;p[72]=120;p[96]=3;p[120]='/';p[121]='x';mulib_distro_view v;assert(mulib_elfinterp(p,sizeof p,&v)&&v.n==2);
return 0;
}
