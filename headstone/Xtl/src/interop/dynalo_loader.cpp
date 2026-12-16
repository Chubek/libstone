#include <dynalo/dynalo.hpp>

#include <cstdio>
#include <exception>
#include <filesystem>

namespace {
void copyError(char *err, unsigned long errsz, const char *message) {
    if (err && errsz) std::snprintf(err, errsz, "%s", message);
}
}

extern "C" {

void *Xtl_DynaloOpen(const char *path, char *err, unsigned long errsz) {
    if (!path || !*path) {
        copyError(err, errsz, "library path is required");
        return nullptr;
    }
    try {
        std::error_code ec;
        // Prefer an existing local file, even when the path is just its basename.
        if (std::filesystem::is_regular_file(path, ec)) {
            const auto absolute = std::filesystem::absolute(path, ec);
            if (!ec) return dynalo::open(absolute.string());
        }
        return dynalo::open(path);
    } catch (const std::exception &e) {
        copyError(err, errsz, e.what());
        return nullptr;
    }
}

void *Xtl_DynaloSymbol(void *handle, const char *name, char *err, unsigned long errsz) {
    if (!handle || !name) {
        copyError(err, errsz, "invalid library handle or symbol name");
        return nullptr;
    }
    try {
        auto symbol = dynalo::get_function<void()>(static_cast<dynalo::native::handle>(handle), name);
        return reinterpret_cast<void *>(symbol);
    } catch (const std::exception &e) {
        copyError(err, errsz, e.what());
        return nullptr;
    }
}

void Xtl_DynaloClose(void *handle) {
    if (!handle) return;
    try {
        dynalo::close(static_cast<dynalo::native::handle>(handle));
    } catch (const std::exception &) {
        // The FFI close operation has no error return.
    }
}

}
