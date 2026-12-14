#include <dynalo/dynalo.hpp>

#include <cstdio>
#include <exception>
#include <string>

extern "C" {

void *Xtl_DynaloOpen(const char *path, char *err, unsigned long errsz) {
    try {
        return new dynalo::library(std::string(path ? path : ""));
    } catch (const std::exception &e) {
        if (err && errsz) std::snprintf(err, errsz, "%s", e.what());
        return nullptr;
    } catch (...) {
        if (err && errsz) std::snprintf(err, errsz, "%s", "unknown dynamic loader error");
        return nullptr;
    }
}

void *Xtl_DynaloSymbol(void *handle, const char *name, char *err, unsigned long errsz) {
    if (!handle || !name) {
        if (err && errsz) std::snprintf(err, errsz, "%s", "invalid library handle or symbol name");
        return nullptr;
    }
    try {
        auto *lib = static_cast<dynalo::library *>(handle);
        auto fn = lib->get_function<void()>(std::string(name));
        return reinterpret_cast<void *>(fn);
    } catch (const std::exception &e) {
        if (err && errsz) std::snprintf(err, errsz, "%s", e.what());
        return nullptr;
    } catch (...) {
        if (err && errsz) std::snprintf(err, errsz, "%s", "unknown symbol lookup error");
        return nullptr;
    }
}

void Xtl_DynaloClose(void *handle) {
    delete static_cast<dynalo::library *>(handle);
}

}
