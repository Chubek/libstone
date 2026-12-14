/* Asynchronous handler portion of the Tcl source compatibility API. */
#ifndef XTL_TCL_ASYNC_H
#define XTL_TCL_ASYNC_H

#include "tcl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Tcl_AsyncHandler_ *Tcl_AsyncHandler;
typedef int Tcl_AsyncProc(void *clientData, Tcl_Interp *interp, int code);

Tcl_AsyncHandler Tcl_AsyncCreate(Tcl_AsyncProc *proc, void *clientData);
void Tcl_AsyncMark(Tcl_AsyncHandler async);
int Tcl_AsyncMarkFromSignal(Tcl_AsyncHandler async, int sigNumber);
int Tcl_AsyncInvoke(Tcl_Interp *interp, int code);
void Tcl_AsyncDelete(Tcl_AsyncHandler async);
int Tcl_AsyncReady(void);

#ifdef __cplusplus
}
#endif
#endif
