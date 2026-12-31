#include "mulib-pkgdelta.h"
#include <assert.h>
int main(void) {
unsigned char b[]={1,2},l[]={3},o[3];mulib_pkgdelta_op ops[]={{0,2,0},{0,1,1}};size_t n;assert(mulib_pkgdelta(b,2,l,1,ops,2,o,3,&n)&&n==3&&o[2]==3);
return 0;
}
