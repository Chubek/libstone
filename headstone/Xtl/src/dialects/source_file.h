#ifndef XTL_SOURCE_FILE_H
#define XTL_SOURCE_FILE_H

#include "xtl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Read exact file bytes. On success *out owns one reference. */
int Xtl_ReadSourceFile(Xtl_Interp *interp, const char *path, Xtl_Obj **out);

#ifdef __cplusplus
}
#endif

#endif
