#ifndef XTL_TCL_ENVIRONMENT_H
#define XTL_TCL_ENVIRONMENT_H

/* Included by tcl.h after the common Tcl types. */
#include <sys/stat.h>

const char *Tcl_FindExecutable(const char *argv0);
const char *Tcl_GetNameOfExecutable(void);
char *Tcl_GetCwd(Tcl_Interp *interp, Tcl_DString *bufferPtr);
int Tcl_Chdir(const char *dirName);
const char *Tcl_GetHostName(void);
int Tcl_PutEnv(const char *assignment);
int Tcl_Access(const char *path, int mode);
int Tcl_Stat(const char *path, struct stat *statPtr);

#endif
