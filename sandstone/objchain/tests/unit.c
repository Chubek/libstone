#include "objchain.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(p) do { if(!(p)) { fprintf(stderr,"failed: %s (%s)\n",#p,e.text); return 1; } } while(0)
int main(void) {
    OcError e={0}; unsigned char p[8]={0}; OcBytes b={0}; OcObject o={0}; uint32_t id;
    CHECK(!oc_fix(p,4,R_X86_64_PLT32,0x401040,-4,0x401001,&e) && p[0]==0x3b && !p[1]);
    CHECK(!oc_fix(p,8,R_X86_64_64,0x200,8,0,&e) && p[0]==8 && p[1]==2);
    CHECK(oc_fix(p,4,R_X86_64_PC32,UINT64_MAX,0,0,&e)<0);
    CHECK(oc_fix(p,4,R_X86_64_32S,UINT32_MAX,0,0,&e)<0);
    CHECK(oc_fix(p,3,R_X86_64_32,0,0,0,&e)<0);
    CHECK(oc_fix(p,8,255,1,0,0,&e)<0);
    CHECK(oc_range(2,2,0) && !oc_range(2,3,UINT64_MAX));
    CHECK(!oc_hex("00ff",&b,&e) && b.n==2 && b.p[1]==255);
    CHECK(oc_hex("zz",&b,&e)<0 && b.n==2);
    CHECK(!oc_section(&o,".bss",SHT_NOBITS,SHF_ALLOC|SHF_WRITE,8,&id,&e));
    CHECK(!oc_contents(&o,id,NULL,16,&e) && !o.sec[id].b.n && o.sec[id].size==16);
    CHECK(oc_contents(&o,id,p,1,&e)<0);
    CHECK(!oc_check(&o,&e));
    CHECK(oc_section(&o,".bad",SHT_PROGBITS,0,3,&id,&e)<0);
    free(b.p); oc_free(&o); return 0;
}
