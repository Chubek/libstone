#define _POSIX_C_SOURCE 200809L
#include "internal.h"
#include "interop/channels_internal.h"

#include <errno.h>
#include <limits.h>
#include <unistd.h>

enum { OP_BLOCKED, OP_CLOSE, OP_CONFIGURE, OP_COPY, OP_EOF, OP_EVENT, OP_FLUSH, OP_GETS,
       OP_ISBINARY, OP_NAMES, OP_PENDING, OP_PIPE, OP_PUTS, OP_READ, OP_SEEK, OP_TELL, OP_TRUNCATE };

static Tcl_Channel lookup(Xtl_Interp *ip, const char *name)
{
    Tcl_Channel handle = Tcl_GetChannel(ip, name, NULL);
    if (!handle) Xtl_SetError(ip, "can not find channel named \"%s\"", name);
    return handle;
}

static int fail_io(Xtl_Interp *ip, const char *operation, Tcl_Channel ch)
{
    int err = errno;
    if (err == EBUSY && (!strcmp(operation, "reading") || !strcmp(operation, "writing")))
        return Xtl_SetError(ip, "channel \"%s\" is busy", Tcl_GetChannelName(ch));
    Tcl_SetErrno(err);
    const char *message = Tcl_PosixError(ip);
    return Xtl_SetError(ip, "error %s \"%s\": %s", operation, Tcl_GetChannelName(ch), message);
}

static int check_direction(Xtl_Interp *ip, Tcl_Channel ch, int direction)
{
    if (Tcl_GetChannelMode(ch) & direction) return XTL_OK;
    return Xtl_SetError(ip, "channel \"%s\" wasn't opened for %s", Tcl_GetChannelName(ch),
                        direction == TCL_WRITABLE ? "writing" : "reading");
}

static int socket_cmd(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)data;
    const char *local = NULL; int localport = 0, port = 0, i = 1;
    while (i < objc - 2 && Xtl_GetString(objv[i])[0] == '-') {
        const char *flag = Xtl_GetString(objv[i++]);
        if (!strcmp(flag, "--")) break;
        if (!strcmp(flag, "-async") || !strcmp(flag, "-server"))
            return Xtl_SetError(ip, "socket option %s is not implemented", flag);
        if (i >= objc - 2) return Xtl_WrongArgs(ip, "socket ?-myaddr addr? ?-myport port? host port");
        if (!strcmp(flag, "-myaddr")) {
            int n; local = Xtl_GetStringFromObj(objv[i++], &n);
            if (memchr(local, 0, (size_t)n)) return Xtl_SetError(ip, "address contains NUL");
        } else if (!strcmp(flag, "-myport")) {
            if (Tcl_GetIntFromObj(ip, objv[i++], &localport) != TCL_OK) return XTL_ERROR;
        } else return Xtl_SetError(ip, "unknown socket option %s", flag);
    }
    if (objc - i != 2) return Xtl_WrongArgs(ip, "socket ?-myaddr addr? ?-myport port? host port");
    int n; const char *host = Xtl_GetStringFromObj(objv[i], &n);
    if (memchr(host, 0, (size_t)n)) return Xtl_SetError(ip, "host contains NUL");
    if (Tcl_GetIntFromObj(ip, objv[i+1], &port) != TCL_OK) return XTL_ERROR;
    Tcl_Channel ch = Tcl_OpenTcpClient(ip, port, host, local, localport, 0);
    if (!ch) return XTL_ERROR;
    Tcl_RegisterChannel(ip, ch);
    if (!Tcl_IsChannelRegistered(ip, ch)) { Tcl_Close(NULL, ch); return Xtl_SetError(ip, "could not register channel"); }
    Tcl_SetObjResult(ip, Tcl_NewStringObj(Tcl_GetChannelName(ch), -1));
    return XTL_OK;
}

static int open_cmd(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)data;
    if (objc < 2 || objc > 4)
        return Xtl_WrongArgs(ip, "open fileName ?access? ?permissions?");
    int path_length;
    const char *path = Xtl_GetStringFromObj(objv[1], &path_length);
    if (*path != '|' && memchr(path, 0, (size_t)path_length))
        return Xtl_SetError(ip, "file name contains a null character");
    const char *mode = objc >= 3 ? Xtl_GetString(objv[2]) : "r";
    int permissions = 0666;
    if (objc == 4 && Tcl_GetIntFromObj(ip, objv[3], &permissions) != TCL_OK) return XTL_ERROR;
    Tcl_Channel handle = *path == '|' ? Xtl_OpenPipeline(ip, path + 1, path_length - 1, mode)
                                      : Tcl_OpenFileChannel(ip, path, mode, permissions);
    if (!handle) return XTL_ERROR;
    Tcl_RegisterChannel(ip, handle);
    if (!Tcl_IsChannelRegistered(ip, handle)) {
        Tcl_Close(NULL, handle);
        return Xtl_SetError(ip, "could not register channel");
    }
    Tcl_SetObjResult(ip, Tcl_NewStringObj(Tcl_GetChannelName(handle), -1));
    return XTL_OK;
}

static int pid_cmd(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)data;
    if (objc == 1) {
        Tcl_SetObjResult(ip, Tcl_NewWideIntObj(getpid()));
        return XTL_OK;
    }
    if (objc != 2) return Xtl_WrongArgs(ip, "pid ?channelId?");
    const char *name = Xtl_GetString(objv[1]);
    Tcl_Channel ch = lookup(ip, name);
    if (!ch) Tcl_SetErrorCode(ip, "TCL", "LOOKUP", "CHANNEL", name, NULL);
    return ch ? Xtl_PipelinePids(ip, ch) : XTL_ERROR;
}

static int configure_channel(Xtl_Interp *ip, Tcl_Channel ch, int objc, Xtl_Obj *const *objv)
{
    if (objc <= 1) {
        Tcl_DString value;
        Tcl_DStringInit(&value);
        int rc = Tcl_GetChannelOption(ip, ch, objc ? Xtl_GetString(objv[0]) : NULL, &value);
        if (rc == TCL_OK) Tcl_DStringResult(ip, &value);
        else Tcl_DStringFree(&value);
        return rc;
    }
    if (objc % 2) return Xtl_SetError(ip, "expected channel option and value pairs");
    for (int i = 0; i < objc; i += 2) {
        if (Tcl_SetChannelOption(ip, ch, Xtl_GetString(objv[i]), Xtl_GetString(objv[i + 1])) != TCL_OK)
            return XTL_ERROR;
    }
    Xtl_ResetResult(ip);
    return XTL_OK;
}

static int copy_channel(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    if (objc < 3 || !(objc % 2))
        return Xtl_WrongArgs(ip, "fcopy inputChan outputChan ?-size size? ?-command callback?");
    Tcl_WideInt limit = -1;
    Tcl_Obj *callback = NULL;
    for (int i = 3; i < objc; i += 2) {
        const char *opt = Xtl_GetString(objv[i]);
        if (!strcmp(opt, "-command")) callback = objv[i + 1];
        else if (strcmp(opt, "-size")) return Xtl_SetError(ip, "bad channel copy option \"%s\"", opt);
        else if (Tcl_GetWideIntFromObj(ip, objv[i + 1], &limit) != TCL_OK) return XTL_ERROR;
    }
    Tcl_Channel in = lookup(ip, Xtl_GetString(objv[1]));
    if (!in || check_direction(ip, in, TCL_READABLE) != XTL_OK) return XTL_ERROR;
    Tcl_Channel out = lookup(ip, Xtl_GetString(objv[2]));
    if (!out || check_direction(ip, out, TCL_WRITABLE) != XTL_OK) return XTL_ERROR;
    return Xtl_ChannelCopy(ip, in, out, limit, callback);
}

static int write_value(Xtl_Interp *ip, Tcl_Channel ch, Xtl_Obj *value, int nonewline)
{
    if (check_direction(ip, ch, TCL_WRITABLE) != XTL_OK) return XTL_ERROR;
    if (Tcl_WriteObj(ch, value) < 0 ||
        (!nonewline && Tcl_WriteChars(ch, "\n", 1) < 0)) return fail_io(ip, "writing", ch);
    Xtl_ResetResult(ip);
    return XTL_OK;
}

static int read_value(Xtl_Interp *ip, Tcl_Channel ch, int line, int nonewline, Xtl_Obj *arg)
{
    if (check_direction(ip, ch, TCL_READABLE) != XTL_OK) return XTL_ERROR;
    Tcl_WideInt limit = -1;
    if (!line && arg) {
        if (Tcl_GetWideIntFromObj(ip, arg, &limit) != TCL_OK) return XTL_ERROR;
        if (limit < 0) return Xtl_SetError(ip, "expected non-negative integer but got \"%s\"", Xtl_GetString(arg));
        if (limit > PTRDIFF_MAX) return Xtl_SetError(ip, "channel read count out of range");
    }
    Tcl_Obj *value = Tcl_NewObj();
    Tcl_IncrRefCount(value);
    Tcl_Size chars = line ? Tcl_GetsObj(ch, value) : Tcl_ReadChars(ch, value, (Tcl_Size)limit, 0);
    int rc = XTL_OK;
    if (chars < 0 && !(line && (Tcl_Eof(ch) || Tcl_InputBlocked(ch)))) {
        rc = fail_io(ip, "reading", ch);
    } else if (line && arg) {
        rc = Xtl_SetVar(ip, Xtl_GetString(arg), value, XTL_LEAVE_ERR_MSG);
        if (rc == XTL_OK) Tcl_SetObjResult(ip, Tcl_NewWideIntObj(chars));
    } else {
        if (nonewline) {
            Tcl_Size length;
            const char *bytes = Tcl_GetStringFromObj(value, &length);
            if (length && bytes[length - 1] == '\n') {
                Tcl_Obj *shortened = chars == 1 ? Tcl_NewObj() : Tcl_GetRange(value, 0, chars - 2);
                Tcl_IncrRefCount(shortened);
                Tcl_DecrRefCount(value);
                value = shortened;
            }
        }
        Tcl_SetObjResult(ip, value);
    }
    Tcl_DecrRefCount(value);
    return rc;
}

static int close_channel(Xtl_Interp *ip, Tcl_Channel ch, Xtl_Obj *arg)
{
    if (arg) {
        static const char *const names[] = {"read", "write", NULL};
        int index;
        if (Tcl_GetIndexFromObj(ip, arg, names, "direction", 0, &index) != TCL_OK) return XTL_ERROR;
        int direction = index ? TCL_WRITABLE : TCL_READABLE;
        if (!(Tcl_GetChannelMode(ch) & direction))
            return Xtl_SetError(ip, "Half-close of %s-side not possible, side not opened or already closed",
                                names[index]);
        if (Tcl_GetChannelMode(ch) == (TCL_READABLE|TCL_WRITABLE))
            return Tcl_CloseEx(ip, ch, index ? TCL_CLOSE_WRITE : TCL_CLOSE_READ);
    }
    int rc = Tcl_IsChannelRegistered(ip, ch) ? Tcl_UnregisterChannel(ip, ch) : Tcl_Close(ip, ch);
    if (rc == TCL_OK) Xtl_ResetResult(ip);
    else {
        Tcl_Size length;
        const char *message = Tcl_GetStringFromObj(Tcl_GetObjResult(ip), &length);
        if (length && message[length - 1] == '\n')
            Tcl_SetObjResult(ip, Tcl_NewStringObj(message, length - 1));
    }
    return rc;
}

static int seek_channel(Xtl_Interp *ip, Tcl_Channel ch, Xtl_Obj *offset_obj, Xtl_Obj *origin_obj)
{
    Tcl_WideInt offset;
    if (Tcl_GetWideIntFromObj(ip, offset_obj, &offset) != TCL_OK) return XTL_ERROR;
    static const char *const origins[] = {"start", "current", "end", NULL};
    static const int modes[] = {SEEK_SET, SEEK_CUR, SEEK_END};
    int origin = 0;
    if (origin_obj && Tcl_GetIndexFromObj(ip, origin_obj, origins, "origin", 0, &origin) != TCL_OK)
        return XTL_ERROR;
    if (Tcl_Seek(ch, offset, modes[origin]) < 0) return fail_io(ip, "during seek on", ch);
    Xtl_ResetResult(ip);
    return XTL_OK;
}

static int truncate_channel(Xtl_Interp *ip, Tcl_Channel ch, Xtl_Obj *arg)
{
    if (check_direction(ip, ch, TCL_WRITABLE) != XTL_OK) return XTL_ERROR;
    Tcl_WideInt length;
    if (arg) {
        if (Tcl_GetWideIntFromObj(ip, arg, &length) != TCL_OK) return XTL_ERROR;
        if (length < 0) return Xtl_SetError(ip, "cannot truncate to negative length of file");
    } else {
        length = Tcl_Tell(ch);
        if (length < 0) return fail_io(ip, "getting position of", ch);
    }
    if (Tcl_TruncateChannel(ch, length) != TCL_OK) return fail_io(ip, "truncating", ch);
    Xtl_ResetResult(ip);
    return XTL_OK;
}

static int channel_op(int op, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    int ix = 1, nonewline = 0, pending = 0;
    if ((op == OP_READ || (op == OP_PUTS && objc > 2)) && objc > 1 &&
        !strcmp(Xtl_GetString(objv[1]), "-nonewline")) {
        nonewline = 1;
        ix++;
    }
    if (op == OP_COPY) return copy_channel(ip, objc, objv);
    if (op == OP_NAMES) {
        if (objc > 2) return Xtl_WrongArgs(ip, "chan names ?pattern?");
        return Tcl_GetChannelNamesEx(ip, objc == 2 ? Xtl_GetString(objv[1]) : NULL);
    }
    if (op == OP_PIPE) {
        if (objc != 1) return Xtl_WrongArgs(ip, "chan pipe");
        Tcl_Channel in, out;
        if (Tcl_CreatePipe(ip, &in, &out, 0) != TCL_OK) return XTL_ERROR;
        Tcl_Obj *names[] = {Tcl_NewStringObj(Tcl_GetChannelName(in), -1),
                            Tcl_NewStringObj(Tcl_GetChannelName(out), -1)};
        Tcl_SetObjResult(ip, Tcl_NewListObj(2, names));
        return XTL_OK;
    }
    if (op == OP_PENDING) {
        static const char *const modes[] = {"input", "output", NULL};
        if (objc != 3) return Xtl_WrongArgs(ip, "chan pending mode channelId");
        if (Tcl_GetIndexFromObj(ip, objv[ix++], modes, "mode", 0, &pending) != TCL_OK)
            return XTL_ERROR;
    }
    if (op == OP_PUTS && objc - ix == 1) {
        Tcl_Channel ch = lookup(ip, "stdout");
        return ch ? write_value(ip, ch, objv[ix], nonewline) : XTL_ERROR;
    }
    if (ix >= objc) return Xtl_WrongArgs(ip, "command channelId ?arg ...?");
    Tcl_Channel ch = lookup(ip, Xtl_GetString(objv[ix++]));
    if (!ch) return XTL_ERROR;
    int remaining = objc - ix;
    Xtl_Obj *arg = remaining ? objv[ix] : NULL;
    switch (op) {
    case OP_EVENT: {
        static const char *const events[] = {"readable", "writable", NULL};
        int index;
        if (remaining < 1 || remaining > 2)
            return Xtl_WrongArgs(ip, "fileevent channelId readable|writable ?script?");
        if (Tcl_GetIndexFromObj(ip, arg, events, "event", 0, &index) != TCL_OK) return XTL_ERROR;
        int mask = index ? TCL_WRITABLE : TCL_READABLE;
        if (!(Tcl_GetChannelMode(ch) & mask))
            return Xtl_SetError(ip, "channel is not %s", index ? "writable" : "readable");
        return Xtl_ChannelEvent(ip, ch, mask, remaining == 2 ? objv[ix + 1] : NULL);
    }
    case OP_CONFIGURE:
        return configure_channel(ip, ch, remaining, objv + ix);
    case OP_PUTS:
        if (remaining != 1) return Xtl_WrongArgs(ip, "puts ?-nonewline? ?channelId? string");
        return write_value(ip, ch, arg, nonewline);
    case OP_CLOSE:
        if (remaining > 1) return Xtl_WrongArgs(ip, "close channelId ?direction?");
        return close_channel(ip, ch, arg);
    case OP_SEEK:
        if (remaining < 1 || remaining > 2) return Xtl_WrongArgs(ip, "seek channelId offset ?origin?");
        return seek_channel(ip, ch, arg, remaining == 2 ? objv[ix + 1] : NULL);
    case OP_TRUNCATE:
        if (remaining > 1) return Xtl_WrongArgs(ip, "chan truncate channelId ?length?");
        return truncate_channel(ip, ch, arg);
    case OP_GETS:
    case OP_READ:
        if (remaining > 1 || (nonewline && remaining))
            return Xtl_WrongArgs(ip, op == OP_READ ? "read ?-nonewline? channelId ?numChars?" :
                                                   "gets channelId ?varName?");
        return read_value(ip, ch, op == OP_GETS, nonewline, arg);
    default:
        if (remaining) return Xtl_WrongArgs(ip, "command channelId");
        break;
    }

    Tcl_WideInt result;
    switch (op) {
    case OP_BLOCKED:
        if (check_direction(ip, ch, TCL_READABLE) != XTL_OK) return XTL_ERROR;
        result = Tcl_InputBlocked(ch);
        break;
    case OP_EOF: result = Tcl_Eof(ch); break;
    case OP_ISBINARY: result = Xtl_ChannelIsBinary(ch); break;
    case OP_PENDING:
        if (!(Tcl_GetChannelMode(ch) & (pending ? TCL_WRITABLE : TCL_READABLE))) result = -1;
        else result = pending ? Tcl_OutputBuffered(ch) : Tcl_InputBuffered(ch);
        break;
    case OP_TELL: result = Tcl_Tell(ch); break;
    case OP_FLUSH:
        if (check_direction(ip, ch, TCL_WRITABLE) != XTL_OK) return XTL_ERROR;
        if (Tcl_Flush(ch) != TCL_OK) return fail_io(ip, "flushing", ch);
        Xtl_ResetResult(ip);
        return XTL_OK;
    default: return XTL_ERROR;
    }
    Tcl_SetObjResult(ip, Tcl_NewWideIntObj(result));
    return XTL_OK;
}

static int dispatch(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    return channel_op((int)(intptr_t)data, ip, objc, objv);
}

static int chan_cmd(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)data;
    static const char *const commands[] = {
        "blocked", "close", "configure", "copy", "eof", "event", "flush", "gets", "isbinary",
        "names", "pending", "pipe", "puts", "read", "seek", "tell", "truncate", NULL
    };
    if (objc < 2) return Xtl_WrongArgs(ip, "chan subcommand ?arg ...?");
    int op;
    if (Tcl_GetIndexFromObj(ip, objv[1], commands, "subcommand", 0, &op) != TCL_OK)
        return XTL_ERROR;
    return channel_op(op, ip, objc - 1, objv + 1);
}

int Xtl_ChannelsCmdInit(Xtl_Interp *ip)
{
    static const struct { const char *name; int op; } commands[] = {
        {"fblocked", OP_BLOCKED}, {"close", OP_CLOSE}, {"read", OP_READ}, {"gets", OP_GETS},
        {"seek", OP_SEEK}, {"tell", OP_TELL}, {"eof", OP_EOF}, {"flush", OP_FLUSH},
        {"puts", OP_PUTS}, {"fconfigure", OP_CONFIGURE}, {"fcopy", OP_COPY},
        {"fileevent", OP_EVENT}
    };
    if (Xtl_CreateObjCommand(ip, "open", open_cmd, NULL, NULL) != XTL_OK ||
        Xtl_CreateObjCommand(ip, "socket", socket_cmd, NULL, NULL) != XTL_OK ||
        Xtl_CreateObjCommand(ip, "pid", pid_cmd, NULL, NULL) != XTL_OK ||
        Xtl_CreateObjCommand(ip, "chan", chan_cmd, NULL, NULL) != XTL_OK) return XTL_ERROR;
    for (size_t i = 0; i < sizeof(commands)/sizeof(commands[0]); ++i) {
        if (Xtl_CreateObjCommand(ip, commands[i].name, dispatch,
                                (void *)(intptr_t)commands[i].op, NULL) != XTL_OK) return XTL_ERROR;
    }
    return XTL_OK;
}
