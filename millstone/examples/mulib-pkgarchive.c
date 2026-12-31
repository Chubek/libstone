#include "mulib-pkgarchive.h"
#include <assert.h>
int main(void) {
unsigned char b[33]={0};memcpy(b,"SPKG001",7);b[8]=1;b[32]=42;mulib_pkgarchive_parts p;assert(mulib_pkgarchive_open(b,sizeof b,&p)&&p.metadata.n==1&&p.metadata.p[0]==42);
return 0;
}
