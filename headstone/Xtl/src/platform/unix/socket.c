#include "../../runtime/internal.h"

#include <errno.h>
#include <string.h>

int Xtl_PlatformSocketInit(Xtl_Interp *ip) {
    (void)ip;
    return XTL_OK;
}

void Xtl_PlatformSocketCleanup(void) {
}

const char *Xtl_PlatformSocketErrorString(int errorCode) {
    return strerror(errorCode ? errorCode : errno);
}
