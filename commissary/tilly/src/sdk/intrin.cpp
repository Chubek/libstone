/* intrin.cpp - intrinsic registry, arity-checked invocation, symbol binding.
 *
 * An intrinsic is a native callable (`file_read`, `peg_compile`, `markup_html`)
 * that directives and the library runtime invoke.  The registry owns copies of
 * each descriptor's name and signature plus a stable `tilly_intrin_desc_t`
 * whose string fields point into that owned storage.  Function pointers and
 * user data are borrowed: they must outlive the registration.
 *
 * Iteration order is insertion order everywhere (register, at, destroy).
 * `lookup` is an exact byte-wise comparison; no case folding, no trimming.
 *
 * Invocation policy
 * -----------------
 * `tilly_intrin_invoke` zeroes `*out` before calling the handler.  On a
 * non-OK handler status the value is left exactly as the handler left it:
 * the handler owns cleanup of anything it partially wrote.  The registry
 * never destroys a value on the failure path because it cannot know whether
 * the contents are initialized.
 */
#include <cstddef>
#include <string>
#include <string_view>

#include "internal.hpp"
#include "tilly/TillyCore.h"
#include "tilly/TillyDiagnostics.h"
#include "tilly/TillyFFI.h"
#include "tilly/TillyIntrin.h"

namespace {

constexpr const char *kCodeInvalid = "tilly.intrin.invalid";
constexpr const char *kCodeDuplicate = "tilly.intrin.duplicate";
constexpr const char *kCodeMissing = "tilly.intrin.missing";
constexpr const char *kCodeArity = "tilly.intrin.arity";
constexpr const char *kCodeUnsupported = "tilly.intrin.unsupported";
constexpr const char *kCodeSymbol = "tilly.intrin.symbol";
constexpr const char *kCodeInternal = "tilly.intrin.internal";

tilly_status_t invalid(tilly_diagnostics_t *diagnostics, const char *what) {
    std::string message = what;
    return tilly_detail::fail(diagnostics, kCodeInvalid,
                              tilly_detail::view(message), TILLY_INVALID_ARGUMENT);
}

/* Exact-name scan in insertion order.  Registries are small (a few dozen
 * entries), so a linear scan keeps the observable order and avoids a second
 * index that could drift. */
tilly_intrin_entry *find_entry(tilly_intrin_t *registry, std::string_view name) {
    if (!registry)
        return nullptr;
    for (auto &entry : registry->entries) {
        if (entry && entry->name.size() == name.size() &&
            std::string_view(entry->name).compare(name) == 0)
            return entry.get();
    }
    return nullptr;
}

/* A diagnostics object to report through.  Registry diagnostics win; the
 * executor's object is the fallback when the registry has none. */
tilly_diagnostics_t *diagnostics_for(const tilly_intrin_t *registry,
                                     const tilly_executor_t *executor) {
    if (registry && registry->diagnostics)
        return registry->diagnostics;
    if (executor && executor->diagnostics)
        return executor->diagnostics;
    return nullptr;
}

std::string arity_message(size_t argc, size_t min_args, size_t max_args) {
    std::string message = "intrinsic expects ";
    message += std::to_string(min_args);
    if (max_args == SIZE_MAX) {
        message += " or more argument(s), got ";
    } else if (max_args == min_args) {
        message += " argument(s), got ";
    } else {
        message += "..";
        message += std::to_string(max_args);
        message += " argument(s), got ";
    }
    message += std::to_string(argc);
    return message;
}

} // namespace

extern "C" tilly_intrin_t *tilly_intrin_registry_create(tilly_diagnostics_t *diagnostics) {
    try {
        auto *registry = new (std::nothrow) tilly_intrin_t();
        if (!registry)
            return nullptr;
        registry->diagnostics = diagnostics;
        return registry;
    } catch (...) {
        return nullptr;
    }
}

extern "C" void tilly_intrin_registry_destroy(tilly_intrin_t *registry) {
    try {
        delete registry;
    } catch (...) {
        /* A destructor must not propagate across the C ABI. */
    }
}

extern "C" tilly_status_t tilly_intrin_register(tilly_intrin_t *registry,
                                               const tilly_intrin_desc_t *descriptor) {
    if (!registry)
        return TILLY_INVALID_ARGUMENT;
    if (!descriptor)
        return invalid(registry->diagnostics, "intrinsic descriptor is null");

    try {
        if (descriptor->struct_size != 0 &&
            descriptor->struct_size < sizeof(tilly_intrin_desc_t))
            return invalid(registry->diagnostics,
                           "intrinsic descriptor struct_size is too small");
        if (!descriptor->name.data || descriptor->name.size == 0)
            return invalid(registry->diagnostics, "intrinsic name is empty");
        if (descriptor->max_args != SIZE_MAX &&
            descriptor->min_args > descriptor->max_args)
            return invalid(registry->diagnostics,
                           "intrinsic min_args exceeds max_args");

        const std::string_view name = tilly_detail::as_view(descriptor->name);
        if (find_entry(registry, name)) {
            std::string message = "intrinsic '";
            message.append(name);
            message += "' is already registered";
            return tilly_detail::fail(registry->diagnostics, kCodeDuplicate,
                                      tilly_detail::view(message), TILLY_REJECT);
        }

        auto entry = std::make_unique<tilly_intrin_entry>();
        entry->name = tilly_detail::copy(descriptor->name);
        entry->signature = tilly_detail::copy(descriptor->signature);

        entry->pub.struct_size = sizeof(tilly_intrin_desc_t);
        entry->pub.name = tilly_detail::view(entry->name);
        entry->pub.signature = tilly_detail::view(entry->signature);
        entry->pub.min_args = descriptor->min_args;
        entry->pub.max_args = descriptor->max_args;
        entry->pub.flags = descriptor->flags;
        entry->pub.invoke = descriptor->invoke;
        entry->pub.user = descriptor->user;

        /* The entry is heap allocated, so the published descriptor and its
         * string pointers stay stable across later vector growth. */
        registry->entries.push_back(std::move(entry));
        return TILLY_OK;
    } catch (const std::bad_alloc &) {
        return TILLY_OUT_OF_MEMORY;
    } catch (...) {
        return tilly_detail::fail(registry->diagnostics, kCodeInternal,
                                  TILLY_STRING("intrinsic registration failed"),
                                  TILLY_FAIL);
    }
}

extern "C" tilly_status_t tilly_intrin_register_all(tilly_intrin_t *registry,
                                                    const tilly_intrin_desc_t *descriptors,
                                                    size_t count) {
    if (!registry)
        return TILLY_INVALID_ARGUMENT;
    if (count != 0 && !descriptors)
        return invalid(registry->diagnostics,
                       "intrinsic descriptor array is null");

    /* Array order.  The first failure stops the batch but leaves every
     * earlier registration in place. */
    for (size_t index = 0; index < count; ++index) {
        const tilly_status_t status =
            tilly_intrin_register(registry, &descriptors[index]);
        if (status != TILLY_OK)
            return status;
    }
    return TILLY_OK;
}

extern "C" tilly_status_t tilly_intrin_unregister(tilly_intrin_t *registry,
                                                  tilly_string_t name) {
    if (!registry)
        return TILLY_INVALID_ARGUMENT;

    try {
        const std::string_view wanted = tilly_detail::as_view(name);
        for (size_t index = 0; index < registry->entries.size(); ++index) {
            const auto &entry = registry->entries[index];
            if (entry && entry->name.size() == wanted.size() &&
                std::string_view(entry->name).compare(wanted) == 0) {
                registry->entries.erase(registry->entries.begin() +
                                        static_cast<std::ptrdiff_t>(index));
                return TILLY_OK;
            }
        }
        std::string message = "intrinsic '";
        message.append(wanted);
        message += "' is not registered";
        return tilly_detail::fail(registry->diagnostics, kCodeMissing,
                                  tilly_detail::view(message), TILLY_NOT_FOUND);
    } catch (const std::bad_alloc &) {
        return TILLY_OUT_OF_MEMORY;
    } catch (...) {
        return tilly_detail::fail(registry->diagnostics, kCodeInternal,
                                  TILLY_STRING("intrinsic unregistration failed"),
                                  TILLY_FAIL);
    }
}

extern "C" const tilly_intrin_desc_t *tilly_intrin_lookup(const tilly_intrin_t *registry,
                                                          tilly_string_t name) {
    try {
        tilly_intrin_entry *entry =
            find_entry(const_cast<tilly_intrin_t *>(registry),
                       tilly_detail::as_view(name));
        return entry ? &entry->pub : nullptr;
    } catch (...) {
        return nullptr;
    }
}

extern "C" size_t tilly_intrin_count(const tilly_intrin_t *registry) {
    if (!registry)
        return 0;
    return registry->entries.size();
}

extern "C" const tilly_intrin_desc_t *tilly_intrin_at(const tilly_intrin_t *registry,
                                                      size_t index) {
    if (!registry || index >= registry->entries.size())
        return nullptr;
    const auto &entry = registry->entries[index];
    return entry ? &entry->pub : nullptr;
}

extern "C" tilly_status_t tilly_intrin_invoke(tilly_executor_t *executor,
                                              const tilly_intrin_t *registry,
                                              tilly_string_t name,
                                              const tilly_value_t *args,
                                              size_t argc, tilly_value_t *out) {
    if (!registry || !out)
        return TILLY_INVALID_ARGUMENT;
    if (!args && argc != 0)
        return invalid(diagnostics_for(registry, executor),
                       "intrinsic argument array is null");

    try {
        tilly_diagnostics_t *diagnostics = diagnostics_for(registry, executor);
        const std::string_view wanted = tilly_detail::as_view(name);

        const tilly_intrin_desc_t *descriptor = tilly_intrin_lookup(registry, name);
        if (!descriptor) {
            std::string message = "intrinsic '";
            message.append(wanted);
            message += "' is not registered";
            return tilly_detail::fail(diagnostics, kCodeMissing,
                                      tilly_detail::view(message), TILLY_NOT_FOUND);
        }

        if (argc < descriptor->min_args ||
            (descriptor->max_args != SIZE_MAX && argc > descriptor->max_args)) {
            const std::string message =
                arity_message(argc, descriptor->min_args, descriptor->max_args);
            return tilly_detail::fail(diagnostics, kCodeArity,
                                      tilly_detail::view(message), TILLY_REJECT);
        }

        if (!descriptor->invoke) {
            std::string message = "intrinsic '";
            message.append(wanted);
            message += "' has no native implementation";
            return tilly_detail::fail(diagnostics, kCodeUnsupported,
                                      tilly_detail::view(message),
                                      TILLY_UNSUPPORTED);
        }

        /* Fresh output slot for the handler.  A non-OK return leaves the
         * handler-owned partial value alone; see the file comment. */
        *out = tilly_value_t{};
        return descriptor->invoke(executor, args, argc, out, descriptor->user);
    } catch (const std::bad_alloc &) {
        return TILLY_OUT_OF_MEMORY;
    } catch (...) {
        return tilly_detail::fail(diagnostics_for(registry, executor),
                                  kCodeInternal,
                                  TILLY_STRING("intrinsic handler threw an exception"),
                                  TILLY_FAIL);
    }
}

extern "C" tilly_status_t tilly_intrin_bind_symbol(tilly_intrin_t *registry,
                                                   void *library,
                                                   tilly_string_t name,
                                                   tilly_string_t symbol,
                                                   tilly_string_t signature,
                                                   uint32_t flags,
                                                   tilly_diagnostics_t *diagnostics) {
    if (!registry)
        return TILLY_INVALID_ARGUMENT;
    if (!library)
        return invalid(diagnostics ? diagnostics : registry->diagnostics,
                       "library handle is null");
    if (!name.data || name.size == 0)
        return invalid(diagnostics ? diagnostics : registry->diagnostics,
                       "intrinsic name is empty");
    if (!symbol.data || symbol.size == 0)
        return invalid(diagnostics ? diagnostics : registry->diagnostics,
                       "symbol name is empty");

    try {
        /* tilly_ffi_symbol wants a NUL-terminated name; the caller's slice is
         * not required to be. */
        const std::string symbol_name = tilly_detail::copy(symbol);
        tilly_diagnostics_t *target =
            diagnostics ? diagnostics : registry->diagnostics;

        void *function = tilly_ffi_symbol(
            static_cast<tilly_ffi_library_t *>(library), symbol_name.c_str());
        if (!function) {
            std::string message = "symbol '";
            message += symbol_name;
            message += "' was not found in the library";
            return tilly_detail::fail(target, kCodeSymbol,
                                      tilly_detail::view(message),
                                      TILLY_NOT_FOUND);
        }

        /* The symbol's real prototype is unknown, so the registration is
         * variadic; the handler performs its own argument validation. */
        tilly_intrin_desc_t descriptor{};
        descriptor.struct_size = sizeof(tilly_intrin_desc_t);
        descriptor.name = name;
        descriptor.signature = signature;
        descriptor.min_args = 0;
        descriptor.max_args = SIZE_MAX;
        descriptor.flags = flags;
        descriptor.invoke = reinterpret_cast<tilly_intrin_fn>(function);
        descriptor.user = nullptr;

        return tilly_intrin_register(registry, &descriptor);
    } catch (const std::bad_alloc &) {
        return TILLY_OUT_OF_MEMORY;
    } catch (...) {
        return tilly_detail::fail(diagnostics ? diagnostics : registry->diagnostics,
                                  kCodeInternal,
                                  TILLY_STRING("intrinsic symbol binding failed"),
                                  TILLY_FAIL);
    }
}
