#ifndef SEQUENTIR_XTL_H
#define SEQUENTIR_XTL_H
#include "sequentir/embed.h"
#include "tcl.h"
#ifdef __cplusplus
extern "C" {
#endif
/* The caller keeps context alive until interp and its command are deleted. */
int seq_xtl_install(Tcl_Interp *, seq_context *);
#ifdef __cplusplus
}
#endif
#endif
