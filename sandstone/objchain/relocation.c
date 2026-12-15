#include "objchain.h"
int oc_width(uint32_t t) {
    switch(t) {
    case R_X86_64_NONE:
    case R_X86_64_64: case R_X86_64_PC64:
    case R_X86_64_PC32: case R_X86_64_PLT32:
    case R_X86_64_32: case R_X86_64_32S:
        return oc_target_width(EM_X86_64,t);
    default:
        return -1;
    }
}
