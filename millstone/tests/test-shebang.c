#include "mulib-shebang.h"
#include <assert.h>
int main(void) {
const unsigned char p[]="#!/bin/sh -e\n";mulib_distro_view i,a;assert(mulib_shebang(p,sizeof p-1,&i,&a)&&i.n==7&&a.n==2);
return 0;
}
