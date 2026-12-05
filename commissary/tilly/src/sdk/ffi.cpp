/* ffi.cpp - foreign library and symbol access for the Tilly SDK.
 *
 * Implements the frozen TillyFFI.h ABI.  The module is deliberately narrow:
 * it opens shared objects, resolves symbols, and performs best-effort calls
 * that pass integer, pointer, and C string values in the platform's integer
 * argument registers.
 *
 * Portability notes
 * -----------------
 * tilly_ffi_call() dispatches through a function pointer whose parameter list
 * is N uint64_t values.  On the SysV AMD64 ABI (and the System V-derived
 * Darwin and ARM64 ABIs for integer arguments) integer, pointer, and C string
 * arguments all occupy the general purpose argument registers, so this works
 * for prototypes such as `int add(int, int)` and
 * `const char *echo(const char *)`.
 *
 * It does NOT support floating point arguments or results, aggregates,
 * variadic callees, or callbacks.  The header states the same restriction.
 * A library that needs those cases must publish a `tilly_intrin_fn` shim.
 *
 * A TILLY_FFI_INT result is the full 64-bit return register interpreted as a
 * signed integer.  A callee declared to return a 32-bit int is subject to the
 * platform's extension rule (on x86-64, writing eax zero-extends the result),
 * so a negative int returns as its unsigned 32-bit value.  Where the sign
 * matters, declare the callee, or its tilly_intrin_fn shim, with a 64-bit
 * integer return type.
 */
#include <dlfcn.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <unordered_map>
#include <utility>

#include "internal.hpp"
#include "tilly/TillyFFI.h"

namespace {

/* `tilly_ffi_library` is frozen and shared with every translation unit, and
 * the contract forbids adding fields to it.  `tilly_ffi_symbol()` has no
 * diagnostics parameter, so remember which diagnostics object (if any) was
 * supplied to `tilly_ffi_open()` in a private side table keyed by the handle.
 *
 * The table itself is intentionally leaked: a library outlives `main()` in
 * embeddings that hold handles in global state, and a leaked mutex avoids any
 * static destruction order hazard. */
struct DiagnosticsTable {
    std::mutex mutex;
    std::unordered_map<const tilly_ffi_library_t *, tilly_diagnostics_t *> entries;
};

DiagnosticsTable &diagnostics_table() {
    static DiagnosticsTable *instance = new DiagnosticsTable();
    return *instance;
}

/* Translate the public flag bits into dlopen() mode bits.
 *
 * The documented default is RTLD_LAZY | RTLD_LOCAL.  TILLY_FFI_GLOBAL wins
 * when both visibility bits are supplied, mirroring dlopen(), where
 * RTLD_GLOBAL takes precedence over RTLD_LOCAL. */
int dlopen_mode(uint32_t flags) {
    int mode = (flags & TILLY_FFI_NOW) ? RTLD_NOW : RTLD_LAZY;
    mode |= (flags & TILLY_FFI_GLOBAL) ? RTLD_GLOBAL : RTLD_LOCAL;
    return mode;
}

tilly_diagnostics_t *diagnostics_for(const tilly_ffi_library_t *library) {
    std::lock_guard<std::mutex> lock(diagnostics_table().mutex);
    auto it = diagnostics_table().entries.find(library);
    return it == diagnostics_table().entries.end() ? nullptr : it->second;
}

/* Read an FFI type tag without loading a possibly invalid enum value.  A C
 * caller can put any integer in the `type` field; comparing or switching on
 * the enum directly would be undefined behaviour in C++ (UBSan flags it), so
 * copy the tag bytes out and range-check the integer instead. */
int type_code(const tilly_ffi_type_t &type) {
    int code = 0;
    const size_t bytes = sizeof(type) < sizeof(code) ? sizeof(type) : sizeof(code);
    std::memcpy(&code, &type, bytes);
    return code;
}

/* Invoke `function` with exactly N integer-class arguments.  Using an explicit
 * arity keeps the call site well formed for every count from 0 to 8 instead of
 * relying on a variadic prototype. */
template <size_t... I>
uint64_t call_with_arity(void *function, const uint64_t *values,
                         std::index_sequence<I...>) {
    using function_t = uint64_t (*)(decltype(uint64_t(I))...);
    return reinterpret_cast<function_t>(function)(values[I]...);
}

uint64_t call_any(void *function, const uint64_t *values, size_t argc) {
    switch (argc) {
    case 0:
        return call_with_arity(function, values, std::make_index_sequence<0>{});
    case 1:
        return call_with_arity(function, values, std::make_index_sequence<1>{});
    case 2:
        return call_with_arity(function, values, std::make_index_sequence<2>{});
    case 3:
        return call_with_arity(function, values, std::make_index_sequence<3>{});
    case 4:
        return call_with_arity(function, values, std::make_index_sequence<4>{});
    case 5:
        return call_with_arity(function, values, std::make_index_sequence<5>{});
    case 6:
        return call_with_arity(function, values, std::make_index_sequence<6>{});
    case 7:
        return call_with_arity(function, values, std::make_index_sequence<7>{});
    case 8:
        return call_with_arity(function, values, std::make_index_sequence<8>{});
    default:
        return 0; /* unreachable: the caller bounds argc at eight */
    }
}

} // namespace

extern "C" tilly_ffi_library_t *tilly_ffi_open(const char *path, uint32_t flags,
                                               tilly_diagnostics_t *diagnostics) {
    try {
        auto library =
            std::unique_ptr<tilly_ffi_library_t>(new (std::nothrow) tilly_ffi_library_t());
        if (!library)
            return nullptr;
        /* The handle owns a private copy of the path for tilly_ffi_path(). */
        library->path = path ? path : "";

        /* Clear any stale error so a NULL handle can be attributed to this
         * call rather than to an earlier dlopen()/dlsym() failure. */
        (void)::dlerror();
        void *handle = ::dlopen(path, dlopen_mode(flags));
        if (!handle) {
            const char *error = ::dlerror();
            if (diagnostics)
                tilly_diagnostics_error(
                    diagnostics, "tilly.ffi.open", tilly_span_t{},
                    "cannot open shared library '%s': %s",
                    path ? path : "(main program)",
                    error ? error : "unknown dlopen failure");
            return nullptr;
        }

        library->handle = handle;
        try {
            std::lock_guard<std::mutex> lock(diagnostics_table().mutex);
            diagnostics_table().entries[library.get()] = diagnostics;
        } catch (...) {
            ::dlclose(handle);
            throw;
        }
        return library.release();
    } catch (...) {
        /* The C ABI must never see an exception. */
        return nullptr;
    }
}

extern "C" void tilly_ffi_close(tilly_ffi_library_t *library) {
    if (!library)
        return;
    try {
        {
            std::lock_guard<std::mutex> lock(diagnostics_table().mutex);
            diagnostics_table().entries.erase(library);
        }
        void *handle = library->handle;
        library->handle = nullptr;
        delete library;
        if (handle)
            ::dlclose(handle);
    } catch (...) {
        /* Swallow: close is best effort and must not throw. */
    }
}

extern "C" void *tilly_ffi_symbol(tilly_ffi_library_t *library, const char *name) {
    /* A NULL library is a caller error, not a crash: the executor probes
     * optional libraries this way. */
    if (!library)
        return nullptr;

    try {
        tilly_diagnostics_t *diagnostics = diagnostics_for(library);
        if (!name) {
            if (diagnostics)
                tilly_diagnostics_error(diagnostics, "tilly.ffi.symbol", tilly_span_t{},
                                        "cannot resolve a NULL symbol name in '%s'",
                                        library->path.c_str());
            return nullptr;
        }

        (void)::dlerror();
        void *symbol = ::dlsym(library->handle, name);
        if (!symbol) {
            const char *error = ::dlerror();
            if (diagnostics)
                tilly_diagnostics_error(
                    diagnostics, "tilly.ffi.symbol", tilly_span_t{},
                    "cannot resolve symbol '%s' in '%s': %s", name,
                    library->path.c_str(),
                    error ? error : "unknown dlsym failure");
            return nullptr;
        }
        return symbol;
    } catch (...) {
        return nullptr;
    }
}

extern "C" void *tilly_ffi_host_symbol(const char *name) {
    if (!name)
        return nullptr;
    try {
        (void)::dlerror();
        return ::dlsym(RTLD_DEFAULT, name);
    } catch (...) {
        return nullptr;
    }
}

extern "C" const char *tilly_ffi_path(const tilly_ffi_library_t *library) {
    if (!library)
        return nullptr;
    return library->path.c_str();
}

extern "C" tilly_status_t tilly_ffi_call(void *function, const tilly_ffi_arg_t *args,
                                         size_t argc, tilly_ffi_arg_t *result) {
    try {
        if (!function)
            return TILLY_INVALID_ARGUMENT;
        if (argc > 8)
            return TILLY_INVALID_ARGUMENT;
        if (argc > 0 && !args)
            return TILLY_INVALID_ARGUMENT;
        const int result_code = result ? type_code(result->type) : -1;
        if (result && (result_code < TILLY_FFI_VOID || result_code > TILLY_FFI_CSTRING))
            return TILLY_INVALID_ARGUMENT;

        uint64_t values[8] = {0, 0, 0, 0, 0, 0, 0, 0};
        for (size_t index = 0; index < argc; ++index) {
            switch (type_code(args[index].type)) {
            case TILLY_FFI_VOID:
                values[index] = 0;
                break;
            case TILLY_FFI_INT:
                values[index] = static_cast<uint64_t>(args[index].as.integer);
                break;
            case TILLY_FFI_POINTER:
                values[index] =
                    static_cast<uint64_t>(reinterpret_cast<uintptr_t>(args[index].as.pointer));
                break;
            case TILLY_FFI_CSTRING:
                /* CSTRING arguments are NUL terminated and borrowed for the
                 * duration of the call; a NULL pointer is passed through. */
                values[index] = static_cast<uint64_t>(
                    reinterpret_cast<uintptr_t>(args[index].as.cstring));
                break;
            default:
                return TILLY_INVALID_ARGUMENT;
            }
        }

        uint64_t returned = call_any(function, values, argc);

        if (result) {
            switch (result_code) {
            case TILLY_FFI_VOID:
                /* No value to communicate; the caller ignores the scratch
                 * return register. */
                result->type = TILLY_FFI_VOID;
                break;
            case TILLY_FFI_INT:
                result->type = TILLY_FFI_INT;
                result->as.integer = static_cast<int64_t>(returned);
                break;
            case TILLY_FFI_POINTER:
                result->type = TILLY_FFI_POINTER;
                result->as.pointer =
                    reinterpret_cast<void *>(static_cast<uintptr_t>(returned));
                break;
            case TILLY_FFI_CSTRING:
                result->type = TILLY_FFI_CSTRING;
                result->as.cstring =
                    reinterpret_cast<const char *>(static_cast<uintptr_t>(returned));
                break;
            default:
                return TILLY_INVALID_ARGUMENT; /* unreachable after validation */
            }
        }
        return TILLY_OK;
    } catch (...) {
        /* The C ABI must never see an exception. */
        return TILLY_FAIL;
    }
}
