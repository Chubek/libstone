#include "shared.h"
#include <dlfcn.h>
#include <stdio.h>

static void *report(char *error, size_t capacity, const char *message)
{
    if (error && capacity)
        snprintf(error, capacity, "%s", message ? message : "null shared object address");
    return NULL;
}

void *oc_shared_open(const char *path, char *error, size_t capacity)
{
    if (!path || !*path) return report(error, capacity, "empty library path");
    void *handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    return handle ? handle : report(error, capacity, dlerror());
}

void *oc_shared_symbol(void *handle, const char *name, char *error, size_t capacity)
{
    if (!handle || !name || !*name) return report(error, capacity, "invalid symbol lookup");
    dlerror();
    void *address = dlsym(handle, name);
    const char *message = dlerror();
    return message || !address ? report(error, capacity, message) : address;
}

void oc_shared_close(void *handle)
{
    if (handle) dlclose(handle);
}
