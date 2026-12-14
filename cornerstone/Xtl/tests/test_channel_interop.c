#define _POSIX_C_SOURCE 200809L
#include "xtl.h"
#include "xtl_tcl_channels.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            fprintf(stderr, "%s:%d: %s", __FILE__, __LINE__, #condition);       \
            if (interp) fprintf(stderr, ": %s", Xtl_GetStringResult(interp));    \
            fputc('\n', stderr);                                                \
            goto cleanup;                                                       \
        }                                                                       \
    } while (0)

static int set_string(Xtl_Interp *interp, const char *name, const char *value)
{
    Xtl_Obj *obj = Xtl_NewStringObj(value, -1);
    if (!obj) return XTL_ERROR;
    int status = Xtl_SetVar(interp, name, obj, 0);
    Xtl_DecrRefCount(obj);
    return status;
}

int main(void)
{
    Xtl_Interp *interp = NULL;
    int status = EXIT_FAILURE;
    int fd = -1;
    int created = 0;
    const char *tmp = getenv("TMPDIR");
    if (!tmp || !*tmp) tmp = "/tmp/opencode";
    size_t size = strlen(tmp) + sizeof("/xtl-channel-interop-XXXXXX");
    char *path = malloc(size);
    if (!path) return EXIT_FAILURE;
    snprintf(path, size, "%s/xtl-channel-interop-XXXXXX", tmp);

    fd = mkstemp(path);
    CHECK(fd >= 0);
    created = 1;
    int close_status = close(fd);
    fd = -1;
    CHECK(close_status == 0);

    interp = Xtl_CreateInterp();
    CHECK(interp != NULL);
    CHECK(set_string(interp, "testPath", path) == XTL_OK);

    /* A script-opened channel is discoverable and writable through the C API;
     * script reads observe the same file position and data. */
    CHECK(Xtl_Eval(interp,
        "set scriptChannel [open $testPath w+]; "
        "puts -nonewline $scriptChannel abc; set scriptChannel") == XTL_OK);
    Tcl_Channel channel = Tcl_GetChannel(interp, Xtl_GetStringResult(interp), NULL);
    CHECK(channel != NULL);
    CHECK(Tcl_Seek(channel, 0, SEEK_END) == 3);
    CHECK(Tcl_Write(channel, "DEF", 3) == 3);
    CHECK(Xtl_Eval(interp, "seek $scriptChannel 0; read $scriptChannel") == XTL_OK);
    CHECK(strcmp(Xtl_GetStringResult(interp), "abcDEF") == 0);
    CHECK(Xtl_Eval(interp, "close $scriptChannel") == XTL_OK);

    /* A C-opened, registered channel is readable and closeable from Tcl. */
    channel = Tcl_OpenFileChannel(interp, path, "r", 0666);
    CHECK(channel != NULL);
    Tcl_RegisterChannel(interp, channel);
    CHECK(Tcl_IsChannelRegistered(interp, channel));
    CHECK(set_string(interp, "cChannel", Tcl_GetChannelName(channel)) == XTL_OK);
    CHECK(Xtl_Eval(interp, "chan names $cChannel") == XTL_OK);
    CHECK(strcmp(Xtl_GetStringResult(interp), Tcl_GetChannelName(channel)) == 0);
    CHECK(Xtl_Eval(interp, "read $cChannel") == XTL_OK);
    CHECK(strcmp(Xtl_GetStringResult(interp), "abcDEF") == 0);
    CHECK(Xtl_Eval(interp, "close $cChannel") == XTL_OK);
    CHECK(Xtl_Eval(interp, "catch {read $cChannel}") == XTL_OK);
    CHECK(strcmp(Xtl_GetStringResult(interp), "1") == 0);

    /* Configuration and read-ahead belong to the handle. A C-side seek or
     * read sees exactly the same raw position as script-level operations. */
    CHECK(Xtl_Eval(interp, "set ch [open $testPath w+]; set ch") == XTL_OK);
    channel = Tcl_GetChannel(interp, Xtl_GetStringResult(interp), NULL);
    CHECK(channel != NULL);
    CHECK(Tcl_SetChannelOption(interp, channel, "-translation", "crlf crlf") == TCL_OK);
    CHECK(Tcl_SetChannelOption(interp, channel, "-buffersize", "32") == TCL_OK);
    CHECK(Xtl_Eval(interp, "fconfigure $ch -translation") == XTL_OK);
    CHECK(strcmp(Xtl_GetStringResult(interp), "crlf crlf") == 0);
    CHECK(Xtl_Eval(interp, "puts -nonewline $ch \"a\\nb\\nc\"") == XTL_OK);
    CHECK(Tcl_OutputBuffered(channel) == 7 && Tcl_Tell(channel) == 7);
    CHECK(Tcl_Seek(channel, 0, SEEK_SET) == 0);
    CHECK(Xtl_Eval(interp, "gets $ch") == XTL_OK);
    CHECK(strcmp(Xtl_GetStringResult(interp), "a") == 0);
    CHECK(Tcl_InputBuffered(channel) == 4 && Tcl_Tell(channel) == 3);
    char bytes[8] = {0};
    CHECK(Tcl_Read(channel, bytes, 2) == 2 && memcmp(bytes, "b\n", 2) == 0);
    CHECK(Tcl_Tell(channel) == 6);
    CHECK(Xtl_Eval(interp, "read $ch") == XTL_OK);
    CHECK(strcmp(Xtl_GetStringResult(interp), "c") == 0);
    CHECK(Tcl_Eof(channel) && Tcl_Tell(channel) == 7 && Tcl_Eof(channel));
    CHECK(Tcl_Seek(channel, -4, SEEK_CUR) == 3);
    CHECK(Tcl_ReadRaw(channel, bytes, 3) == 3 && memcmp(bytes, "b\r\n", 3) == 0);
    CHECK(Xtl_Eval(interp, "chan configure $ch -translation {lf cr}; puts $ch Z; flush $ch") == XTL_OK);
    CHECK(Tcl_Seek(channel, 0, SEEK_SET) == 0);
    CHECK(Tcl_ReadRaw(channel, bytes, 8) == 8 && memcmp(bytes, "a\r\nb\r\nZ\r", 8) == 0);
    CHECK(Tcl_UnregisterChannel(interp, channel) == TCL_OK);
    CHECK(Xtl_Eval(interp, "set ch [open $testPath r]; fconfigure $ch -translation") == XTL_OK);
    CHECK(strcmp(Xtl_GetStringResult(interp), "auto") == 0);

    status = EXIT_SUCCESS;
cleanup:
    if (fd >= 0) close(fd);
    if (interp) Xtl_DeleteInterp(interp);
    if (created && unlink(path) != 0 && status == EXIT_SUCCESS) {
        perror("unlink channel interop temporary file");
        status = EXIT_FAILURE;
    }
    free(path);
    return status;
}
