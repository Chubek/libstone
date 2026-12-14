#include "../../runtime/internal.h"

#if defined(_WIN32)
#include <winsock2.h>
#else
#include <stdio.h>
#endif

#if defined(_WIN32)
static int socketInitCount;
#endif

int Xtl_PlatformSocketInit(Xtl_Interp *ip) {
#if defined(_WIN32)
    WSADATA data;
    int rc;
    if (socketInitCount > 0) {
        socketInitCount++;
        return XTL_OK;
    }
    rc = WSAStartup(MAKEWORD(2, 2), &data);
    if (rc != 0) {
        if (ip) Xtl_SetError(ip, "WSAStartup failed: %d", rc);
        return XTL_ERROR;
    }
    socketInitCount = 1;
#else
    (void)ip;
#endif
    return XTL_OK;
}

void Xtl_PlatformSocketCleanup(void) {
#if defined(_WIN32)
    if (socketInitCount <= 0) return;
    socketInitCount--;
    if (socketInitCount == 0) WSACleanup();
#endif
}

const char *Xtl_PlatformSocketErrorString(int errorCode) {
#if defined(_WIN32)
    static char buffer[64];
    snprintf(buffer, sizeof(buffer), "winsock error %d", errorCode);
    return buffer;
#else
    static char buffer[64];
    snprintf(buffer, sizeof(buffer), "socket error %d", errorCode);
    return buffer;
#endif
}
