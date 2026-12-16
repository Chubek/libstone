#include "xtl_tcl_zlib.h"

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

struct Tcl_ZLibStream_ {
    z_stream z;
    gz_header gzip_header;
    Tcl_Interp *interp;
    Tcl_Command command;
    int mode, format, ended, need_dict, started;
    unsigned char *input, *output, *dict;
    size_t input_len, output_len, dict_len;
};

static int stream_command(ClientData, Tcl_Interp *, int, Tcl_Obj *const *);
static void stream_delete(ClientData);

static int fail(Tcl_Interp *interp, const char *message) {
    if (interp) Tcl_SetObjResult(interp, Tcl_NewStringObj(message, -1));
    return TCL_ERROR;
}

static int append(unsigned char **buffer, size_t *length,
                  const unsigned char *data, size_t count) {
    unsigned char *p;
    if (count > (size_t)TCL_SIZE_MAX - *length) return 0;
    if (!count) return 1;
    p = realloc(*buffer, *length + count);
    if (!p) return 0;
    memcpy(p + *length, data, count);
    *buffer = p;
    *length += count;
    return 1;
}

static unsigned checksum(unsigned value, const unsigned char *bytes,
                         Tcl_Size length, int crc) {
    uLong sum = value;
    if (!bytes) return (unsigned)(crc ? crc32(0, Z_NULL, 0) : adler32(0, Z_NULL, 0));
    while (length > 0) {
        uInt n = length > UINT_MAX ? UINT_MAX : (uInt)length;
        sum = crc ? crc32(sum, bytes, n) : adler32(sum, bytes, n);
        bytes += n;
        length -= n;
    }
    return (unsigned)sum;
}

unsigned Tcl_ZlibCRC32(unsigned v, const unsigned char *p, Tcl_Size n) {
    return checksum(v, p, n, 1);
}
unsigned Tcl_ZlibAdler32(unsigned v, const unsigned char *p, Tcl_Size n) {
    return checksum(v, p, n, 0);
}

int Tcl_ZlibStreamInit(Tcl_Interp *interp, int mode, int format, int level,
                       Tcl_Obj *header, Tcl_ZlibStream *out) {
    Tcl_ZlibStream s;
    int window, rc;
    if (!out) return fail(interp, "missing zlib stream output");
    if (mode != TCL_ZLIB_STREAM_DEFLATE && mode != TCL_ZLIB_STREAM_INFLATE)
        return fail(interp, "invalid zlib stream mode");
    switch (format) {
    case TCL_ZLIB_FORMAT_RAW: window = -15; break;
    case TCL_ZLIB_FORMAT_ZLIB: window = 15; break;
    case TCL_ZLIB_FORMAT_GZIP: window = 31; break;
    case TCL_ZLIB_FORMAT_AUTO:
        if (mode != TCL_ZLIB_STREAM_INFLATE) return fail(interp, "invalid zlib compression format");
        window = 47; break;
    default: return fail(interp, "invalid zlib format");
    }
    if (header && (format == TCL_ZLIB_FORMAT_GZIP || format == TCL_ZLIB_FORMAT_AUTO))
        return fail(interp, "gzip header dictionaries are not supported");
    s = calloc(1, sizeof(*s));
    if (!s) return fail(interp, "out of memory creating zlib stream");
    s->interp = interp; s->mode = mode; s->format = format;
    rc = mode == TCL_ZLIB_STREAM_DEFLATE
        ? deflateInit2(&s->z, level, Z_DEFLATED, window, 8, Z_DEFAULT_STRATEGY)
        : inflateInit2(&s->z, window);
    if (rc != Z_OK) {
        free(s);
        return fail(interp, "cannot initialize zlib stream");
    }
    if (mode == TCL_ZLIB_STREAM_DEFLATE && format == TCL_ZLIB_FORMAT_GZIP) {
        s->gzip_header.os = 255;
        if (deflateSetHeader(&s->z, &s->gzip_header) != Z_OK) {
            deflateEnd(&s->z);
            free(s);
            return fail(interp, "cannot initialize gzip header");
        }
    }
    if (interp) {
        char name[64];
        snprintf(name, sizeof(name), "::xtl_zlib_%p", (void *)s);
        s->command = Tcl_CreateObjCommand(interp, name, stream_command, s, stream_delete);
        if (!s->command) {
            if (mode == TCL_ZLIB_STREAM_DEFLATE) deflateEnd(&s->z);
            else inflateEnd(&s->z);
            free(s);
            return fail(interp, "cannot create zlib stream command");
        }
    }
    *out = s;
    return TCL_OK;
}

Tcl_Obj *Tcl_ZlibStreamGetCommandName(Tcl_ZlibStream s) {
    Tcl_Obj *name;
    if (!s->command) return NULL;
    name = Tcl_NewObj();
    Tcl_GetCommandFullName(s->interp, s->command, name);
    return name;
}
int Tcl_ZlibStreamEof(Tcl_ZlibStream s) { return s->ended; }
int Tcl_ZlibStreamChecksum(Tcl_ZlibStream s) { return (int)s->z.adler; }

/* Process buffered input. Inflate is deliberately deferred until Get so a
 * missing preset dictionary is reported at the documented operation. */
static int process(Tcl_ZlibStream s, int flush) {
    unsigned char block[16384];
    int rc = Z_OK;
    size_t consumed = 0;
    if (s->ended) return TCL_OK;
    while (1) {
        size_t remain = s->input_len - consumed;
        uInt n = remain > UINT_MAX ? UINT_MAX : (uInt)remain;
        s->z.next_in = n ? s->input + consumed : Z_NULL;
        s->z.avail_in = n;
        s->z.next_out = block;
        s->z.avail_out = sizeof(block);
        rc = s->mode == TCL_ZLIB_STREAM_DEFLATE
            ? deflate(&s->z, remain > UINT_MAX ? Z_NO_FLUSH : flush)
            : inflate(&s->z, Z_NO_FLUSH);
        consumed += n - s->z.avail_in;
        if (!append(&s->output, &s->output_len, block, sizeof(block) - s->z.avail_out))
            return fail(s->interp, "out of memory processing zlib stream");
        if (rc == Z_NEED_DICT) {
            s->need_dict = 1;
            if (s->dict && s->dict_len <= UINT_MAX &&
                inflateSetDictionary(&s->z, s->dict, (uInt)s->dict_len) == Z_OK) {
                s->need_dict = 0;
                continue;
            }
            break;
        }
        if (rc == Z_STREAM_END) { s->ended = 1; break; }
        if (rc != Z_OK && rc != Z_BUF_ERROR) break;
        if (consumed == s->input_len && s->z.avail_out != 0) break;
        if (rc == Z_BUF_ERROR) break;
    }
    if (consumed) {
        memmove(s->input, s->input + consumed, s->input_len - consumed);
        s->input_len -= consumed;
    }
    s->z.next_in = Z_NULL;
    s->z.avail_in = 0;
    if (s->need_dict) {
        if (s->interp) {
            char code[32];
            snprintf(code, sizeof(code), "%lu", (unsigned long)s->z.adler);
            Tcl_SetErrorCode(s->interp, "ZLIB", "NEED_DICT", code, NULL);
        }
        return fail(s->interp, "zlib stream needs a compression dictionary");
    }
    if (rc != Z_OK && rc != Z_BUF_ERROR && rc != Z_STREAM_END)
        return fail(s->interp, s->z.msg ? s->z.msg : "zlib stream error");
    return TCL_OK;
}

int Tcl_ZlibStreamPut(Tcl_ZlibStream s, Tcl_Obj *obj, int flush) {
    Tcl_Size len;
    unsigned char *bytes;
    if (s->ended) return fail(s->interp, "zlib stream has already ended");
    if (flush != Z_NO_FLUSH && flush != Z_SYNC_FLUSH &&
        flush != Z_FULL_FLUSH && flush != Z_FINISH)
        return fail(s->interp, "invalid zlib flush mode");
    bytes = Tcl_GetByteArrayFromObj(obj, &len);
    if (len < 0 || !append(&s->input, &s->input_len, bytes, (size_t)len))
        return fail(s->interp, "out of memory buffering zlib input");
    s->started = 1;
    return s->mode == TCL_ZLIB_STREAM_DEFLATE ? process(s, flush) : TCL_OK;
}

int Tcl_ZlibStreamGet(Tcl_ZlibStream s, Tcl_Obj *obj, Tcl_Size count) {
    Tcl_Size old;
    size_t n;
    unsigned char *p;
    if (count < -1) return fail(s->interp, "invalid zlib output count");
    if (s->mode == TCL_ZLIB_STREAM_INFLATE && !s->ended &&
        process(s, Z_NO_FLUSH) != TCL_OK) return TCL_ERROR;
    n = s->output_len;
    if (count >= 0 && (size_t)count < n) n = (size_t)count;
    Tcl_GetByteArrayFromObj(obj, &old);
    if (old < 0 || n > (size_t)(TCL_SIZE_MAX - old))
        return fail(s->interp, "zlib output is too large");
    p = Tcl_SetByteArrayLength(obj, old + (Tcl_Size)n);
    if (n && !p) return fail(s->interp, "out of memory storing zlib output");
    if (n) memcpy(p + old, s->output, n);
    if (n) memmove(s->output, s->output + n, s->output_len - n);
    s->output_len -= n;
    return TCL_OK;
}

void Tcl_ZlibStreamSetCompressionDictionary(Tcl_ZlibStream s, Tcl_Obj *obj) {
    Tcl_Size len = 0;
    unsigned char *bytes = obj ? Tcl_GetByteArrayFromObj(obj, &len) : NULL;
    unsigned char *copy = NULL;
    size_t size = 0;
    if (len < 0 || (size_t)len > UINT_MAX ||
        !append(&copy, &size, bytes, (size_t)len)) {
        fail(s->interp, "invalid compression dictionary");
        return;
    }
    if (s->mode == TCL_ZLIB_STREAM_DEFLATE && obj) {
        if (s->started || deflateSetDictionary(&s->z, bytes, (uInt)len) != Z_OK) {
            free(copy);
            fail(s->interp, "cannot set compression dictionary");
            return;
        }
    }
    if (s->mode == TCL_ZLIB_STREAM_INFLATE && s->format == TCL_ZLIB_FORMAT_RAW &&
        obj && inflateSetDictionary(&s->z, bytes, (uInt)len) != Z_OK) {
        free(copy);
        fail(s->interp, "cannot set compression dictionary");
        return;
    }
    free(s->dict); s->dict = copy; s->dict_len = size;
    if (s->need_dict && obj && inflateSetDictionary(&s->z, bytes, (uInt)len) == Z_OK)
        s->need_dict = 0;
}

int Tcl_ZlibStreamReset(Tcl_ZlibStream s) {
    int rc = s->mode == TCL_ZLIB_STREAM_DEFLATE ? deflateReset(&s->z) : inflateReset(&s->z);
    if (rc != Z_OK) return fail(s->interp, "cannot reset zlib stream");
    if (s->mode == TCL_ZLIB_STREAM_DEFLATE && s->format == TCL_ZLIB_FORMAT_GZIP &&
        deflateSetHeader(&s->z, &s->gzip_header) != Z_OK)
        return fail(s->interp, "cannot reset gzip header");
    s->input_len = s->output_len = 0;
    s->ended = s->need_dict = s->started = 0;
    free(s->dict); s->dict = NULL; s->dict_len = 0;
    return TCL_OK;
}
static int stream_free(Tcl_ZlibStream s) {
    int rc = s->mode == TCL_ZLIB_STREAM_DEFLATE ? deflateEnd(&s->z) : inflateEnd(&s->z);
    free(s->input); free(s->output); free(s->dict); free(s);
    /* zlib reports Z_DATA_ERROR for an unfinished deflate stream. */
    return rc == Z_OK || rc == Z_DATA_ERROR ? TCL_OK : TCL_ERROR;
}
static void stream_delete(ClientData data) {
    Tcl_ZlibStream s = data;
    s->command = NULL;
    (void)stream_free(s);
}
int Tcl_ZlibStreamClose(Tcl_ZlibStream s) {
    if (s->command) return Tcl_DeleteCommandFromToken(s->interp, s->command);
    return stream_free(s);
}

static int stream_command(ClientData data, Tcl_Interp *interp, int objc,
                          Tcl_Obj *const *objv) {
    Tcl_ZlibStream s = data;
    const char *op;
    if (objc < 2) return fail(interp, "missing zlib stream subcommand");
    op = Tcl_GetString(objv[1]);
    if (!strcmp(op, "close") && objc == 2) return Tcl_ZlibStreamClose(s);
    if (!strcmp(op, "reset") && objc == 2) return Tcl_ZlibStreamReset(s);
    if (!strcmp(op, "eof") && objc == 2) {
        Tcl_SetObjResult(interp, Tcl_NewBooleanObj(Tcl_ZlibStreamEof(s)));
        return TCL_OK;
    }
    if (!strcmp(op, "checksum") && objc == 2) {
        Tcl_SetObjResult(interp, Tcl_NewWideUIntObj((unsigned)Tcl_ZlibStreamChecksum(s)));
        return TCL_OK;
    }
    if (!strcmp(op, "put") && objc == 3)
        return Tcl_ZlibStreamPut(s, objv[2], TCL_ZLIB_NO_FLUSH);
    if ((!strcmp(op, "flush") || !strcmp(op, "fullflush") ||
         !strcmp(op, "finalize")) && (objc == 2 || objc == 3)) {
        int flush = !strcmp(op, "flush") ? TCL_ZLIB_FLUSH :
                    !strcmp(op, "fullflush") ? TCL_ZLIB_FULLFLUSH : TCL_ZLIB_FINALIZE;
        Tcl_Obj *empty = NULL;
        int rc;
        if (objc == 2) { empty = Tcl_NewByteArrayObj(NULL, 0); Tcl_IncrRefCount(empty); }
        rc = Tcl_ZlibStreamPut(s, objc == 3 ? objv[2] : empty, flush);
        if (empty) Tcl_DecrRefCount(empty);
        return rc;
    }
    if (!strcmp(op, "get") && (objc == 2 || objc == 3)) {
        Tcl_WideInt count = -1;
        Tcl_Obj *result;
        int rc;
        if (objc == 3 && Tcl_GetWideIntFromObj(interp, objv[2], &count) != TCL_OK)
            return TCL_ERROR;
        if (count < -1 || (unsigned long long)count > (unsigned long long)TCL_SIZE_MAX) {
            if (count != -1) return fail(interp, "invalid zlib output count");
        }
        result = Tcl_NewByteArrayObj(NULL, 0); Tcl_IncrRefCount(result);
        rc = Tcl_ZlibStreamGet(s, result, (Tcl_Size)count);
        if (rc == TCL_OK) Tcl_SetObjResult(interp, result);
        Tcl_DecrRefCount(result);
        return rc;
    }
    return fail(interp, "unsupported zlib stream subcommand or wrong number of arguments");
}

static int oneshot(Tcl_Interp *interp, int mode, int format, Tcl_Obj *data,
                   int level, Tcl_Obj *header) {
    Tcl_ZlibStream s;
    Tcl_Obj *result;
    int rc;
    if (Tcl_ZlibStreamInit(interp, mode, format, level, header, &s) != TCL_OK)
        return TCL_ERROR;
    result = Tcl_NewByteArrayObj(NULL, 0);
    Tcl_IncrRefCount(result);
    rc = Tcl_ZlibStreamPut(s, data, mode == TCL_ZLIB_STREAM_DEFLATE ? Z_FINISH : Z_NO_FLUSH);
    if (rc == TCL_OK) rc = Tcl_ZlibStreamGet(s, result, -1);
    if (rc == TCL_OK && !s->ended) rc = fail(interp, "incomplete zlib stream");
    if (rc == TCL_OK) Tcl_SetObjResult(interp, result);
    Tcl_DecrRefCount(result);
    Tcl_ZlibStreamClose(s);
    return rc;
}
int Tcl_ZlibDeflate(Tcl_Interp *i, int f, Tcl_Obj *d, int l, Tcl_Obj *h) {
    return oneshot(i, TCL_ZLIB_STREAM_DEFLATE, f, d, l, h);
}
int Tcl_ZlibInflate(Tcl_Interp *i, int f, Tcl_Obj *d, Tcl_Size hint, Tcl_Obj *h) {
    if (hint < 0) return fail(i, "invalid zlib buffer size");
    return oneshot(i, TCL_ZLIB_STREAM_INFLATE, f, d, 0, h);
}
