#include "objchain.h"
int oc_fix(unsigned char *dst,size_t n,uint32_t type,uint64_t s,int64_t a,uint64_t p,OcError *e) {
    int w=oc_width(type);
    if(w<0) return oc_error(e,"unsupported x86-64 relocation %u",type);
    if((size_t)w>n) return oc_error(e,"truncated relocation field");
    /* ELF64 address arithmetic wraps at 64 bits before checking whether a
       narrower relocation reconstructs the result by zero/sign extension. */
    uint64_t bits=s+(uint64_t)a;
    if(type==R_X86_64_PC32 || type==R_X86_64_PLT32 || type==R_X86_64_PC64) bits-=p;
    if((type==R_X86_64_32 && bits>UINT32_MAX) ||
       ((type==R_X86_64_32S || type==R_X86_64_PC32 || type==R_X86_64_PLT32) &&
        bits>INT32_MAX && bits<UINT64_MAX-(uint64_t)INT32_MAX))
        return oc_error(e,"relocation %u overflows its field",type);
    for(int i=0;i<w;++i,bits>>=8) dst[i]=(unsigned char)bits;
    return 0;
}
