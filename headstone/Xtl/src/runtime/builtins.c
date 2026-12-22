#include "scope.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <limits.h>

/* The Tcl command concatenates list fragments, not their element vectors. */
static int cmd_concat(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)cd;
    Tcl_Obj *result = Tcl_ConcatObj(objc - 1, objv + 1);
    if (!result) return Xtl_SetError(ip, "out of memory");
    Tcl_SetObjResult(ip, result);
    return XTL_OK;
}

static int cmd_time(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)cd;
    Tcl_WideInt count = 1;
    if (objc < 2 || objc > 3) return Xtl_WrongArgs(ip, "time script ?count?");
    if (objc == 3 && Tcl_GetWideIntFromObj(ip, objv[2], &count) != TCL_OK)
        return XTL_ERROR;
    long long start = Tcl_GetMonotonicTime();
    for (Tcl_WideInt i = 0; i < count; ++i) {
        int rc = Xtl_EvalObjEx(ip, objv[1], 0);
        if (rc != XTL_OK || ip->deleted) return rc;
    }
    double elapsed = count > 0 ? (double)(Tcl_GetMonotonicTime() - start) / (double)count : 0.0;
    char number[64];
    if (count <= 0) strcpy(number, "0");
    else Xtl_FormatDouble(number, sizeof(number), elapsed);
    Xtl_Obj *result = Xtl_ObjPrintf("%s microseconds per iteration", number);
    if (!result) return Xtl_SetError(ip, "out of memory");
    Xtl_SetObjResult(ip, result);
    Xtl_DecrRefCount(result);
    return XTL_OK;
}

static int SetVariableResult(Xtl_Interp *ip, const char *name, Xtl_Obj *value) {
    Xtl_Obj *stored = NULL;
    int status = Xtl_SetVarResult(ip, name, NULL, value, XTL_LEAVE_ERR_MSG, &stored);
    if (status == XTL_OK) Xtl_SetObjResult(ip, stored);
    return status;
}

static int cmd_set(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)cd;
    if (objc < 2 || objc > 3) return Xtl_WrongArgs(ip, "set varName ?newValue?");
    const char *name = objv[1]->bytes;
    if (objc == 3) return SetVariableResult(ip, name, objv[2]);
    Xtl_Obj *value = Xtl_GetVar2Ex(ip, name, NULL, XTL_LEAVE_ERR_MSG);
    if (!value) return XTL_ERROR;
    Xtl_SetObjResult(ip, value);
    return XTL_OK;
}

static int cmd_puts(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)cd;
    int noNewline = objc > 1 && strcmp(objv[1]->bytes, "-nonewline") == 0;
    int index = 1 + noNewline;
    FILE *stream = stdout;
    const char *channel = "stdout";
    if (objc - index == 2) {
        channel = objv[index++]->bytes;
        if (strcmp(channel, "stderr") == 0) stream = stderr;
        else if (strcmp(channel, "stdin") == 0)
            return Xtl_SetError(ip, "channel \"stdin\" wasn't opened for writing");
        else if (strcmp(channel, "stdout") != 0)
            return Xtl_SetError(ip, "can not find channel named \"%s\"", channel);
    }
    if (objc - index != 1)
        return Xtl_WrongArgs(ip, "puts ?-nonewline? ?channelId? string");
    const char *text = Xtl_GetString(objv[index]);
    size_t length = (size_t)objv[index]->length;
    if (fwrite(text, 1, length, stream) != length ||
        (!noNewline && fputc('\n', stream) == EOF) || fflush(stream) == EOF)
        return Xtl_SetError(ip, "error writing \"%s\": %s", channel, strerror(errno));
    Xtl_ResetResult(ip);
    return XTL_OK;
}

static Xtl_Obj *JoinWords(int count, Xtl_Obj *const *words, int separated) {
    if (count == 1) {
        Xtl_IncrRefCount(words[0]);
        return words[0];
    }
    size_t length = separated && count ? (size_t)count - 1 : 0;
    for (int i = 0; i < count; ++i) {
        Xtl_GetString(words[i]);
        if ((size_t)words[i]->length > (size_t)INT_MAX - length) return NULL;
        length += (size_t)words[i]->length;
    }
    char *buffer = dt_malloc(length + 1);
    if (!buffer) return NULL;
    char *out = buffer;
    for (int i = 0; i < count; ++i) {
        if (separated && i) *out++ = ' ';
        memcpy(out, words[i]->bytes, (size_t)words[i]->length);
        out += words[i]->length;
    }
    Xtl_Obj *result = Xtl_NewStringObj(buffer, (int)length);
    dt_free(buffer);
    return result;
}

static int cmd_expr(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)cd;
    if (objc < 2) return Xtl_WrongArgs(ip, "expr arg ?arg ...?");
    Xtl_Obj *expression = JoinWords(objc - 1, objv + 1, 1);
    if (!expression) return Xtl_SetError(ip, "could not allocate expression");
    Xtl_Obj *result = NULL;
    int status = Xtl_ExprObj(ip, expression, &result);
    Xtl_DecrRefCount(expression);
    if (status == XTL_OK) Xtl_SetObjResult(ip, result);
    Xtl_DecrRefCount(result);
    return status;
}

int Xtl_IsBuiltinExpr(Xtl_Interp *ip) {
    CommandEntry *entry = NULL;
    return Xtl_CommandLookup(ip, "expr", &entry) == XTL_OK &&
           entry && entry->proc == cmd_expr;
}
static int cmd_eval(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)cd;
    if (objc < 2) return Xtl_WrongArgs(ip, "eval arg ?arg ...?");
    Xtl_Obj *script = Xtl_ConcatScript(objc - 1, objv + 1);
    if (!script) return Xtl_SetError(ip, "could not allocate script");
    int status = Xtl_EvalObjEx(ip, script, 0);
    Xtl_DecrRefCount(script);
    return status;
}

int Xtl_SourceFile(Xtl_Interp *ip, const char *path) {
#ifdef _WIN32
    extern FILE *Xtl_WindowsOpenUtf8(const char *, const wchar_t *);
    FILE *file = Xtl_WindowsOpenUtf8(path,L"rb");
#else
    FILE *file = fopen(path, "rb");
#endif
    if (!file) return Xtl_SetError(ip, "couldn't read file \"%s\": %s", path, strerror(errno));
    size_t length = 0, capacity = 4096;
    char *buffer = dt_malloc(capacity);
    int status = XTL_OK;
    while (buffer) {
        length += fread(buffer + length, 1, capacity - length, file);
        if (length < capacity || ferror(file)) break;
        if (capacity >= INT_MAX) {
            status = Xtl_SetError(ip, "script file \"%s\" is too large", path);
            break;
        }
        capacity = capacity > INT_MAX / 2 ? INT_MAX : capacity * 2;
        char *larger = dt_realloc(buffer, capacity);
        if (!larger) {
            status = Xtl_SetError(ip, "could not allocate script");
            break;
        }
        buffer = larger;
    }
    if (!buffer) status = Xtl_SetError(ip, "could not allocate script");
    if (ferror(file)) status = Xtl_SetError(ip, "couldn't read file \"%s\": %s", path, strerror(errno));
    fclose(file);
    if (status == XTL_OK) {
        size_t start = length >= 3 && memcmp(buffer, "\xef\xbb\xbf", 3) == 0 ? 3 : 0;
        size_t out = 0;
        for (size_t i = start; i < length && buffer[i] != '\032'; ++i) {
            if (buffer[i] == '\r') {
                buffer[out++] = '\n';
                if (i + 1 < length && buffer[i + 1] == '\n') ++i;
            } else {
                buffer[out++] = buffer[i];
            }
        }
        Xtl_Obj *fileName = Xtl_NewStringObj(path, -1);
        if (fileName) {
            Tcl_Preserve(ip);
            Xtl_Obj *saved = ip->scriptFile;
            ip->scriptFile = fileName;
            status = Xtl_EvalEx(ip, buffer, (int)out, 0);
            if (status == XTL_RETURN) status = Xtl_ConsumeReturn(ip);
            Xtl_DecrRefCount(ip->scriptFile);
            ip->scriptFile = saved;
            Tcl_Release(ip);
        } else {
            status = Xtl_SetError(ip, "could not allocate script file name");
        }
    }
    dt_free(buffer);
    return status;
}

static int cmd_source(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)cd;
    if (objc != 2 && !(objc == 4 && strcmp(objv[1]->bytes, "-encoding") == 0))
        return Xtl_WrongArgs(ip, "source ?-encoding name? fileName");
    if (objc == 4 && strcmp(objv[2]->bytes, "utf-8") != 0)
        return Xtl_SetError(ip, "encoding \"%s\" is not supported", objv[2]->bytes);
    return Xtl_SourceFile(ip, objv[objc - 1]->bytes);
}

static int cmd_incr(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)cd;
    if (objc < 2 || objc > 3) return Xtl_WrongArgs(ip, "incr varName ?increment?");
    const char *name = objv[1]->bytes;
    Xtl_Obj *current = Xtl_GetVar2Ex(ip, name, NULL, 0);
    if (current) Xtl_IncrRefCount(current);
    else current = Xtl_NewIntObj(0);
    Xtl_Obj *step = objc == 3 ? objv[2] : Xtl_NewIntObj(1);
    Xtl_Obj *updated = NULL;
    int status = current && step ? Xtl_AddIntegers(ip, current, step, &updated)
                                 : Xtl_SetError(ip, "could not allocate integer");
    if (objc == 2) Xtl_DecrRefCount(step);
    Xtl_DecrRefCount(current);
    if (status == XTL_OK) status = SetVariableResult(ip, name, updated);
    Xtl_DecrRefCount(updated);
    return status;
}

static int cmd_append(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)cd;
    if (objc < 2) return Xtl_WrongArgs(ip, "append varName ?value ...?");
    if (objc == 2) return cmd_set(NULL, ip, objc, objv);
    const char *name = objv[1]->bytes;
    Xtl_Obj *current = Xtl_GetVarForAppend(ip, name, NULL, 0);
    Xtl_Obj **parts = dt_calloc((size_t)objc - 1, sizeof(*parts));
    if (!parts) return Xtl_SetError(ip, "could not allocate string");
    int count = 0;
    if (current) parts[count++] = current;
    for (int i = 2; i < objc; ++i) parts[count++] = objv[i];
    Xtl_Obj *result = JoinWords(count, parts, 0);
    dt_free(parts);
    if (!result) return Xtl_SetError(ip, "could not allocate string");
    int status = SetVariableResult(ip, name, result);
    Xtl_DecrRefCount(result);
    return status;
}

#ifndef _WIN32
static int cmd_unicode(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    static const char *const subcommands[] = {"tonfc", "tonfd", "tonfkc", "tonfkd", NULL};
    static const Tcl_UnicodeNormalizationForm forms[] = {TCL_NFC, TCL_NFD, TCL_NFKC, TCL_NFKD};
    static const char *const options[] = {"-profile", NULL};
    if (objc < 2) {
        Tcl_WrongNumArgs(ip, 1, objv, "subcommand ?arg ...?");
        return XTL_ERROR;
    }

    int index;
    if (Tcl_GetIndexFromObj(ip, objv[1], subcommands, "subcommand", 0, &index) != TCL_OK) {
        const char *name = Tcl_GetString(objv[1]);
        Tcl_SetErrorCode(ip, "TCL", "LOOKUP", "SUBCOMMAND", name, NULL);
        return Xtl_SetError(ip, "unknown or ambiguous subcommand \"%s\": must be tonfc, tonfd, tonfkc, or tonfkd", name);
    }
    if (objc != 3 && objc != 5) {
        Tcl_WrongNumArgs(ip, 2, objv, "?-profile PROFILE? STRING");
        return XTL_ERROR;
    }

    int profile = TCL_ENCODING_PROFILE_STRICT;
    if (objc == 5) {
        int option;
        if (Tcl_GetIndexFromObj(ip, objv[2], options, "option", 0, &option) != TCL_OK)
            return XTL_ERROR;
        const char *name = Tcl_GetString(objv[3]);
        if (strcmp(name, "replace") == 0) profile = TCL_ENCODING_PROFILE_REPLACE;
        else if (strcmp(name, "strict") != 0)
            return Xtl_SetError(ip, "Invalid value \"%s\" supplied for option \"-profile\". Must be \"strict\" or \"replace\".", name);
    }

    Tcl_Size length;
    const char *bytes = Tcl_GetStringFromObj(objv[objc - 1], &length);
    Tcl_DString result;
    int code = Tcl_UtfToNormalizedDString(ip, bytes, length, forms[index], profile, &result);
    if (code == TCL_OK) Tcl_DStringResult(ip, &result);
    else Tcl_DStringFree(&result);
    return code;
}
#endif

int Xtl_StringInit(Xtl_Interp *ip);
int Xtl_ListInit(Xtl_Interp *ip);
int Xtl_DictInit(Xtl_Interp *ip);
int Xtl_BinaryCmdInit(Xtl_Interp *ip);
int Xtl_RegexpCmdInit(Xtl_Interp *ip);
int Xtl_FormatScanCmdInit(Xtl_Interp *ip);
#ifndef _WIN32
int Xtl_FilesystemCmdInit(Xtl_Interp *ip);
int Xtl_ChannelsCmdInit(Xtl_Interp *ip);
int Xtl_EncodingObjCmd(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv);
#endif
void Xtl_RegisterBuiltins(Xtl_Interp *ip){
    Xtl_CreateObjCommand(ip,"set",cmd_set,NULL,NULL);
    Xtl_CreateObjCommand(ip,"puts",cmd_puts,NULL,NULL);
    Xtl_CreateObjCommand(ip,"expr",cmd_expr,NULL,NULL);
    Xtl_CreateObjCommand(ip,"eval",cmd_eval,NULL,NULL);
    Xtl_CreateObjCommand(ip,"concat",cmd_concat,NULL,NULL);
    Xtl_CreateObjCommand(ip,"time",cmd_time,NULL,NULL);
    Xtl_CreateObjCommand(ip,"subst",Xtl_SubstCmd,NULL,NULL);
    Xtl_CreateObjCommand(ip,"source",cmd_source,NULL,NULL);
    Xtl_CreateObjCommand(ip,"incr",cmd_incr,NULL,NULL);
    Xtl_CreateObjCommand(ip,"append",cmd_append,NULL,NULL);
    Xtl_ControlInit(ip);
    Xtl_VarCmdInit(ip);
    Xtl_ProcCmdInit(ip);
    Xtl_NamespaceCmdInit(ip);
    Xtl_CommandInit(ip);
    Xtl_TraceInit(ip);
    Xtl_EventCmdInit(ip);
    Xtl_StringInit(ip);
    Xtl_ListInit(ip);
    Xtl_DictInit(ip);
    Xtl_BinaryCmdInit(ip);
    Xtl_RegexpCmdInit(ip);
    Xtl_FormatScanCmdInit(ip);
#ifndef _WIN32
    Xtl_FilesystemCmdInit(ip);
    Xtl_ChannelsCmdInit(ip);
    Xtl_CreateObjCommand(ip,"unicode",cmd_unicode,NULL,NULL);
    Xtl_CreateObjCommand(ip,"encoding",Xtl_EncodingObjCmd,NULL,NULL);
#else
    extern int Xtl_WindowsFilesystemInit(Xtl_Interp *);
    Xtl_WindowsFilesystemInit(ip);
#endif
    Xtl_RegisterMathFunctions(ip);
}
