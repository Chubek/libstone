#include "objchain.h"
static const struct { uint32_t id; int width; const char *name; } kinds[] = {
    {R_X86_64_NONE,0,"NONE"},{R_X86_64_64,8,"64"},{R_X86_64_PC64,8,"PC64"},
    {R_X86_64_PC32,4,"PC32"},{R_X86_64_PLT32,4,"PLT32"},
    {R_X86_64_32,4,"32"},{R_X86_64_32S,4,"32S"}
};
int oc_width(uint32_t t) {
    for(size_t i=0;i<sizeof kinds/sizeof *kinds;++i) if(kinds[i].id==t) return kinds[i].width;
    return -1;
}
const char *oc_reloc_name(uint32_t t) {
    for(size_t i=0;i<sizeof kinds/sizeof *kinds;++i) if(kinds[i].id==t) return kinds[i].name;
    return "UNKNOWN";
}
