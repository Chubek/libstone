#include "objchain.h"
int oc_fix(unsigned char *dst,size_t n,uint32_t type,uint64_t s,int64_t a,uint64_t p,OcError *e) {
    int w=oc_width(type);
    if(w<0) return oc_error(e,"unsupported x86-64 relocation %u",type);
    if((size_t)w>n) return oc_error(e,"truncated relocation field");
    __extension__ typedef __int128 W;
    W value=(W)s+a;
    if(type==R_X86_64_PC32 || type==R_X86_64_PLT32 || type==R_X86_64_PC64) value-=p;
    if((type==R_X86_64_32 && (value<0 || value>UINT32_MAX)) ||
       ((type==R_X86_64_32S || type==R_X86_64_PC32 || type==R_X86_64_PLT32) &&
        (value<INT32_MIN || value>INT32_MAX)) ||
       (type==R_X86_64_PC64 && (value<INT64_MIN || value>INT64_MAX)))
        return oc_error(e,"relocation %u overflows its field",type);
    uint64_t bits=(uint64_t)value;
    for(int i=0;i<w;++i,bits>>=8) dst[i]=(unsigned char)bits;
    return 0;
}
