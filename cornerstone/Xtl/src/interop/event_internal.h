#pragma once
#include "tcl.h"

#ifndef _WIN32
/* Internal watches coexist with the public one-handler-per-fd API. */
void Xtl_SetFileWatch(int fd, void *owner, int mask, Tcl_FileProc *proc, void *data);
void Xtl_ClearFileWatch(int fd, void *owner);
#endif
