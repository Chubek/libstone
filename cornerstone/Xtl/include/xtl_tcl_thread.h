#ifndef XTL_TCL_THREAD_H
#define XTL_TCL_THREAD_H

/* May also be included independently, before the umbrella header. */
#include "tcl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Tcl_Condition_ *Tcl_Condition;
typedef struct Tcl_Mutex_ *Tcl_Mutex;
typedef struct Tcl_ThreadDataKey_ *Tcl_ThreadDataKey;
typedef struct Tcl_ThreadId_ *Tcl_ThreadId;
typedef void (Tcl_ExitProc)(void *clientData);
#ifdef _WIN32
typedef unsigned (__stdcall Tcl_ThreadCreateProc)(void *clientData);
#define Tcl_ThreadCreateType unsigned __stdcall
#define TCL_THREAD_CREATE_RETURN return 0
#else
typedef void (Tcl_ThreadCreateProc)(void *clientData);
#define Tcl_ThreadCreateType void
#define TCL_THREAD_CREATE_RETURN
#endif
#define TCL_THREAD_STACK_DEFAULT 0
#define TCL_THREAD_NOFLAGS 0
#define TCL_THREAD_JOINABLE 1
#define TCL_DECLARE_MUTEX(name) static Tcl_Mutex name;

void Tcl_MutexLock(Tcl_Mutex *mutexPtr);
void Tcl_MutexUnlock(Tcl_Mutex *mutexPtr);
void Tcl_MutexFinalize(Tcl_Mutex *mutexPtr);
void Tcl_ConditionNotify(Tcl_Condition *condPtr);
void Tcl_ConditionWait(Tcl_Condition *condPtr, Tcl_Mutex *mutexPtr,
                       const Tcl_Time *timePtr);
void Tcl_ConditionWait2(Tcl_Condition *condPtr, Tcl_Mutex *mutexPtr,
                        long long time);
void Tcl_ConditionFinalize(Tcl_Condition *condPtr);
void *Tcl_GetThreadData(Tcl_ThreadDataKey *keyPtr, Tcl_Size size);
int Tcl_CreateThread(Tcl_ThreadId *idPtr, Tcl_ThreadCreateProc *proc,
                     void *clientData, size_t stackSize, int flags);
int Tcl_JoinThread(Tcl_ThreadId id, int *result);
Tcl_ThreadId Tcl_GetCurrentThread(void);
void Tcl_CreateThreadExitHandler(Tcl_ExitProc *proc, void *clientData);
void Tcl_DeleteThreadExitHandler(Tcl_ExitProc *proc, void *clientData);
void Tcl_FinalizeThread(void);
void Tcl_ExitThread(int status);

#ifdef __cplusplus
}
#endif
#endif
