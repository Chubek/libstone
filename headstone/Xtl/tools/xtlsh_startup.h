#ifndef XTLSH_STARTUP_H
#define XTLSH_STARTUP_H

#include "tcl.h"

#ifdef __cplusplus
extern "C" {
#endif

int xtlsh_set_startup_vars(Xtl_Interp *ip, const char *argv0, int argc,
                          char *const *argv, int interactive);
void xtlsh_flush_standard_output(void);

#ifdef __cplusplus
}
#endif

#endif
