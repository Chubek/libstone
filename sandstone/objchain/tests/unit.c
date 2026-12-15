#define _POSIX_C_SOURCE 200809L
#include "objchain.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#define CHECK(p) do { if(!(p)) { fprintf(stderr,"failed: %s (%s)\n",#p,e.text); return 1; } } while(0)
int main(void) {
    OcError e={0}; unsigned char p[8]={0}; OcBytes b={0}; OcObject o={0}; uint32_t id;
    CHECK(!oc_fix(p,4,R_X86_64_PLT32,0x401040,-4,0x401001,&e) && p[0]==0x3b && !p[1]);
    CHECK(!oc_fix(p,8,R_X86_64_64,0x200,8,0,&e) && p[0]==8 && p[1]==2);
    CHECK(oc_fix(p,4,R_X86_64_PC32,UINT64_C(0x80000000),0,0,&e)<0);
    CHECK(oc_fix(p,4,R_X86_64_32S,UINT32_MAX,0,0,&e)<0);
    CHECK(oc_fix(p,3,R_X86_64_32,0,0,0,&e)<0);
    CHECK(oc_fix(p,8,255,1,0,0,&e)<0);
    CHECK(!oc_fix(p,4,R_X86_64_32S,UINT64_MAX,0,0,&e) &&
          p[0]==255 && p[1]==255 && p[2]==255 && p[3]==255);
    CHECK(!oc_fix(p,4,R_X86_64_PC32,0,-1,0,&e) &&
          p[0]==255 && p[3]==255);
    CHECK(!oc_fix(p,4,R_X86_64_PC32,0,0,UINT64_C(0x80000000),&e) &&
          p[0]==0 && p[3]==0x80);
    CHECK(oc_fix(p,4,R_X86_64_PC32,0,0,UINT64_C(0x80000001),&e)<0);
    CHECK(oc_fix(p,4,R_X86_64_32,0,-1,0,&e)<0);
    CHECK(!oc_fix(p,8,R_X86_64_PC64,UINT64_MAX,0,0,&e) &&
          p[0]==255 && p[7]==255);
    CHECK(!oc_fix(p,8,R_X86_64_64,UINT64_MAX,1,0,&e) &&
          p[0]==0 && p[7]==0);
    CHECK(oc_range(2,2,0) && !oc_range(2,3,UINT64_MAX));
    CHECK(!oc_hex("00ff",&b,&e) && b.n==2 && b.p[1]==255);
    CHECK(oc_hex("zz",&b,&e)<0 && b.n==2);
    CHECK(!oc_section(&o,".bss",SHT_NOBITS,SHF_ALLOC|SHF_WRITE,8,&id,&e));
    CHECK(!oc_contents(&o,id,NULL,16,&e) && !o.sec[id].b.n && o.sec[id].size==16);
    CHECK(oc_contents(&o,id,p,1,&e)<0);
    CHECK(!oc_check(&o,&e));
    CHECK(oc_section(&o,".bad",SHT_PROGBITS,0,3,&id,&e)<0);
    {
        char path[]="/tmp/objchain-unit-XXXXXX";
        int fd=mkstemp(path);
        struct stat st;
        OcObject copy={0};
        CHECK(fd>=0 && !close(fd));
        o.sec[0].align=OC_MAX;
        CHECK(!oc_elf_write(path,&o,&e));
        CHECK(!stat(path,&st) && st.st_size<4096);
        CHECK(!oc_elf_read(path,&copy,&e) &&
              copy.ns==1 && copy.sec[0].align==OC_MAX && copy.sec[0].size==16);
        oc_free(&copy);
        CHECK(!unlink(path));
    }
    {
        OcDwarfBuilder dwarf={0};
        OcObject full={0};
        CHECK(!oc_section(&full,".text",SHT_PROGBITS,SHF_ALLOC|SHF_EXECINSTR,1,&id,&e));
        CHECK(!oc_dwarf_loc(&dwarf,&full,id,0,"unit.s",1,0,&e));
        CHECK(!oc_contents(&full,id,"\xc3",1,&e));
        CHECK(!oc_section(&full,".bss",SHT_NOBITS,SHF_ALLOC|SHF_WRITE,1,&id,&e));
        CHECK(!oc_contents(&full,id,NULL,OC_MAX-1,&e));
        size_t names=full.name_total;
        CHECK(oc_dwarf_emit(&dwarf,&full,&e)<0 && strstr(e.text,"content budget"));
        CHECK(full.ns==2 && !full.ny && !full.nr && full.contents_total==OC_MAX &&
              full.name_total==names && full.sec[0].b.p[0]==0xc3);
        CHECK(!oc_check(&full,&e));
        oc_dwarf_free(&dwarf);
        oc_free(&full);
    }
    free(b.p); oc_free(&o); return 0;
}
