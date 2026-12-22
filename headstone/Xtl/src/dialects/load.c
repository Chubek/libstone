#include "xtl_dialect.h"
#include "source_file.h"
#include "../runtime/internal.h"

#include <errno.h>
#include <limits.h>
#ifndef _WIN32
#include <sys/stat.h>
#endif

int Xtl_ReadSourceFile(Xtl_Interp *interp, const char *path, Xtl_Obj **out) {
    if (!out) return Xtl_SetError(interp, "missing source file output");
    *out = NULL;
    if (!path || !*path) return Xtl_SetError(interp, "missing source file path");

    FILE *file = fopen(path, "rb");
    if (!file) return Xtl_SetError(interp, "could not open \"%s\": %s", path, strerror(errno));

#ifndef _WIN32
    /* Reject known oversized files before buffering them. The read loop also
     * checks the actual length for streams and files that change as we read. */
    struct stat status;
    if (fstat(fileno(file), &status) == 0 &&
        S_ISREG(status.st_mode) && status.st_size > INT_MAX) {
        fclose(file);
        return Xtl_SetError(interp, "source file \"%s\" is too large", path);
    }
#endif

    char chunk[8192];
    char *bytes = NULL;
    size_t length = 0;
    size_t capacity = 0;
    int rc = XTL_OK;
    size_t count;
    while ((count = fread(chunk, 1, sizeof(chunk), file)) != 0) {
        if (count > (size_t)INT_MAX - length) {
            rc = Xtl_SetError(interp, "source file \"%s\" is too large", path);
            break;
        }
        size_t needed = length + count;
        if (needed > capacity) {
            size_t grown = capacity <= (size_t)INT_MAX / 2 ? capacity * 2 : INT_MAX;
            if (grown < needed) grown = needed;
            char *buffer = dt_realloc(bytes, grown);
            if (!buffer) {
                rc = Xtl_SetError(interp, "out of memory reading \"%s\"", path);
                break;
            }
            bytes = buffer;
            capacity = grown;
        }
        memcpy(bytes + length, chunk, count);
        length = needed;
        if (count < sizeof(chunk)) break;
    }
    if (rc == XTL_OK && ferror(file))
        rc = Xtl_SetError(interp, "could not read \"%s\": %s", path, strerror(errno));
    if (fclose(file) != 0 && rc == XTL_OK)
        rc = Xtl_SetError(interp, "could not close \"%s\": %s", path, strerror(errno));
    if (rc == XTL_OK) {
        *out = Xtl_NewStringObj(bytes, (int)length);
        if (!*out) rc = Xtl_SetError(interp, "out of memory reading \"%s\"", path);
    }
    dt_free(bytes);
    return rc;
}

int Xtl_DialectRegistryLoadFile(Xtl_Interp *interp, Xtl_DialectRegistry *registry,
                                const char *name, const char *path) {
    Xtl_Obj *obj;
    if (Xtl_ReadSourceFile(interp, path, &obj) != XTL_OK) return XTL_ERROR;

    Xtl_Dialect *dialect;
    int rc = Xtl_DialectDeserialize(interp, obj, &dialect);
    Xtl_DecrRefCount(obj);
    if (rc == XTL_OK) {
        rc = Xtl_DialectRegistryRegister(interp, registry, name, dialect);
        Xtl_DialectFree(dialect);
    }
    return rc;
}
