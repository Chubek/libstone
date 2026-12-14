#include <dynload/dynload.h>

#include <cstdio>

namespace {
void copyError(char *err, unsigned long errsz, tdyn_status_t status) {
    const char *message = tdyn_last_error();
    if (!message || !*message) message = tdyn_status_string(status);
    if (err && errsz) std::snprintf(err, errsz, "%s", message ? message : "dynamic loader error");
}
}

extern "C" {

void *Xtl_DynaloOpen(const char *path, char *err, unsigned long errsz) {
    tdyn_library_t *lib = nullptr;
    // Dynalo used lazy binding on POSIX; Windows does not support that flag.
#ifdef _WIN32
    const unsigned flags = TDYN_OPEN_NOW | TDYN_OPEN_LOCAL;
#else
    const unsigned flags = TDYN_OPEN_LAZY | TDYN_OPEN_LOCAL;
#endif
    tdyn_status_t status = tdyn_library_open(path ? path : "", flags, &lib);
    if (status != TDYN_OK) {
        copyError(err, errsz, status);
        return nullptr;
    }
    return lib;
}

void *Xtl_DynaloSymbol(void *handle, const char *name, char *err, unsigned long errsz) {
    if (!handle || !name) {
        if (err && errsz) std::snprintf(err, errsz, "%s", "invalid library handle or symbol name");
        return nullptr;
    }
    void *symbol = nullptr;
    tdyn_status_t status = tdyn_library_symbol(static_cast<tdyn_library_t *>(handle), name, &symbol);
    if (status != TDYN_OK) {
        copyError(err, errsz, status);
        return nullptr;
    }
    return symbol;
}

void Xtl_DynaloClose(void *handle) {
    tdyn_library_close(static_cast<tdyn_library_t *>(handle));
}

}
