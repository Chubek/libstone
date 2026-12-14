#ifndef XTL_TCL_CHANNELS_H
#define XTL_TCL_CHANNELS_H

/* Include after tcl.h, or on its own. */
#include "tcl.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct Tcl_Channel_ *Tcl_Channel;
typedef void (Tcl_ChannelProc)(void *, int);
typedef struct Tcl_ChannelTypeVersion_ *Tcl_ChannelTypeVersion;
#define TCL_READABLE (1<<1)
#define TCL_WRITABLE (1<<2)
#define TCL_STDIN (1<<1)
#define TCL_STDOUT (1<<2)
#define TCL_STDERR (1<<3)
#define TCL_ENFORCE_MODE (1<<4)
#define TCL_CHANNEL_VERSION_5 ((Tcl_ChannelTypeVersion) 5)
#define TCL_CLOSE2PROC NULL
#define TCL_CLOSE_READ (1<<1)
#define TCL_CLOSE_WRITE (1<<2)
#define TCL_MODE_BLOCKING 0
#define TCL_MODE_NONBLOCKING 1
#define TCL_CHANNEL_THREAD_INSERT 0
#define TCL_CHANNEL_THREAD_REMOVE 1

typedef int (Tcl_DriverBlockModeProc)(void *, int);
typedef void Tcl_DriverCloseProc;
typedef int (Tcl_DriverClose2Proc)(void *, Tcl_Interp *, int);
typedef int (Tcl_DriverInputProc)(void *, char *, int, int *);
typedef int (Tcl_DriverOutputProc)(void *, const char *, int, int *);
typedef void Tcl_DriverSeekProc;
typedef int (Tcl_DriverSetOptionProc)(void *, Tcl_Interp *, const char *, const char *);
typedef int (Tcl_DriverGetOptionProc)(void *, Tcl_Interp *, const char *, Tcl_DString *);
typedef void (Tcl_DriverWatchProc)(void *, int);
typedef int (Tcl_DriverGetHandleProc)(void *, int, void **);
typedef int (Tcl_DriverFlushProc)(void *);
typedef int (Tcl_DriverHandlerProc)(void *, int);
typedef long long (Tcl_DriverWideSeekProc)(void *, long long, int, int *);
typedef void (Tcl_DriverThreadActionProc)(void *, int);
typedef int (Tcl_DriverTruncateProc)(void *, long long);
typedef struct Tcl_ChannelType {
    const char *typeName;
    Tcl_ChannelTypeVersion version;
    void *closeProc;
    Tcl_DriverInputProc *inputProc;
    Tcl_DriverOutputProc *outputProc;
    void *seekProc;
    Tcl_DriverSetOptionProc *setOptionProc;
    Tcl_DriverGetOptionProc *getOptionProc;
    Tcl_DriverWatchProc *watchProc;
    Tcl_DriverGetHandleProc *getHandleProc;
    Tcl_DriverClose2Proc *close2Proc;
    Tcl_DriverBlockModeProc *blockModeProc;
    Tcl_DriverFlushProc *flushProc;
    Tcl_DriverHandlerProc *handlerProc;
    Tcl_DriverWideSeekProc *wideSeekProc;
    Tcl_DriverThreadActionProc *threadActionProc;
    Tcl_DriverTruncateProc *truncateProc;
} Tcl_ChannelType;

Tcl_Channel Tcl_CreateChannel(const Tcl_ChannelType *, const char *, void *, int);
Tcl_Channel Tcl_OpenFileChannel(Tcl_Interp *, const char *, const char *, int);
Tcl_Channel Tcl_OpenCommandChannel(Tcl_Interp *, Tcl_Size, const char **, int);
Tcl_Channel Tcl_MakeFileChannel(void *, int);
Tcl_Channel Tcl_OpenTcpClient(Tcl_Interp *, int, const char *, const char *, int, int);
int Tcl_CreatePipe(Tcl_Interp *, Tcl_Channel *, Tcl_Channel *, int);
Tcl_Channel Tcl_GetStdChannel(int);
void Tcl_SetStdChannel(Tcl_Channel, int);
void Tcl_RegisterChannel(Tcl_Interp *, Tcl_Channel);
int Tcl_UnregisterChannel(Tcl_Interp *, Tcl_Channel);
int Tcl_DetachChannel(Tcl_Interp *, Tcl_Channel);
int Tcl_IsChannelRegistered(Tcl_Interp *, Tcl_Channel);
int Tcl_IsChannelShared(Tcl_Channel);
int Tcl_IsStandardChannel(Tcl_Channel);
Tcl_Channel Tcl_GetChannel(Tcl_Interp *, const char *, int *);
int Tcl_GetChannelNames(Tcl_Interp *);
int Tcl_GetChannelNamesEx(Tcl_Interp *, const char *);
int Tcl_GetOpenFile(Tcl_Interp *, const char *, int, int, void **);
void *Tcl_GetChannelInstanceData(Tcl_Channel);
const Tcl_ChannelType *Tcl_GetChannelType(Tcl_Channel);
const char *Tcl_GetChannelName(Tcl_Channel);
int Tcl_GetChannelMode(Tcl_Channel);
int Tcl_GetChannelHandle(Tcl_Channel, int, void **);
Tcl_Size Tcl_GetChannelBufferSize(Tcl_Channel);
void Tcl_SetChannelBufferSize(Tcl_Channel, Tcl_Size);
int Tcl_CloseEx(Tcl_Interp *, Tcl_Channel, int);
#define Tcl_Close(interp, chan) Tcl_CloseEx((interp), (chan), 0)
Tcl_Size Tcl_Read(Tcl_Channel, char *, Tcl_Size);
Tcl_Size Tcl_Write(Tcl_Channel, const char *, Tcl_Size);
Tcl_Size Tcl_ReadChars(Tcl_Channel, Tcl_Obj *, Tcl_Size, int);
Tcl_Size Tcl_GetsObj(Tcl_Channel, Tcl_Obj *);
Tcl_Size Tcl_Gets(Tcl_Channel, Tcl_DString *);
Tcl_Size Tcl_WriteChars(Tcl_Channel, const char *, Tcl_Size);
Tcl_Size Tcl_WriteObj(Tcl_Channel, Tcl_Obj *);
Tcl_Size Tcl_Ungets(Tcl_Channel, const char *, Tcl_Size, int);
Tcl_Size Tcl_ReadRaw(Tcl_Channel, char *, Tcl_Size);
Tcl_Size Tcl_WriteRaw(Tcl_Channel, const char *, Tcl_Size);
int Tcl_GetChannelOption(Tcl_Interp *, Tcl_Channel, const char *, Tcl_DString *);
int Tcl_SetChannelOption(Tcl_Interp *, Tcl_Channel, const char *, const char *);
int Tcl_Flush(Tcl_Channel);
int Tcl_Eof(Tcl_Channel);
int Tcl_InputBlocked(Tcl_Channel);
int Tcl_InputBuffered(Tcl_Channel);
int Tcl_OutputBuffered(Tcl_Channel);
long long Tcl_Seek(Tcl_Channel, long long, int);
long long Tcl_Tell(Tcl_Channel);
int Tcl_TruncateChannel(Tcl_Channel, long long);
void Tcl_CreateChannelHandler(Tcl_Channel, int, Tcl_ChannelProc *, void *);
void Tcl_DeleteChannelHandler(Tcl_Channel, Tcl_ChannelProc *, void *);
void Tcl_NotifyChannel(Tcl_Channel, int);

#ifdef __cplusplus
}
#endif
#endif
