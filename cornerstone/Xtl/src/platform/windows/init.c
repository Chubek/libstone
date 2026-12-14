#include "../../runtime/internal.h"

int Xtl_PlatformSocketInit(Xtl_Interp *ip);
void Xtl_PlatformSocketCleanup(void);

const char *Xtl_PlatformName(void) {
    return "windows";
}

int Xtl_PlatformInit(Xtl_Interp *ip) {
    return Xtl_PlatformSocketInit(ip);
}

void Xtl_PlatformCleanup(void) {
    Xtl_PlatformSocketCleanup();
}
