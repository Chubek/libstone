/* environ.cpp - named scopes, bindings and invocation frames.
 *
 * Implements the C ABI declared by tilly/TillyEnviron.h on the layout from
 * internal.hpp.  The properties that matter to the rest of the SDK:
 *
 *   - A scope owns its bindings.  Insertion order is the observable order
 *     (tilly_environ_entry), while an index gives constant-time lookup.
 *   - Defining a name that already exists in the *same* scope is rejected.
 *     A name that exists only in an ancestor is shadowed instead.
 *   - Every stored value is a deep clone (tilly_value_clone), so callers may
 *     release their own copy right after define/assign.
 *   - READONLY rejects assignment only.  IMMUTABLE rejects assignment and
 *     removal.  All other flag bits are stored and reported unchanged.
 *
 * Ownership notes that the frozen header cannot spell out:
 *
 *   - tilly_environ_destroy() releases the scope's bindings and the scope
 *     object, and nothing else.  It never destroys the borrowed parent; a
 *     child scope must be destroyed by whoever created it (the frame, or the
 *     embedder for tilly_environ_child()).
 *   - tilly_frame_destroy() destroys every scope the frame owns, including
 *     the local scope created by tilly_frame_create(), but never the borrowed
 *     global scope.  Popping down to the frame root is refused so the frame
 *     always owns at least one scope.
 *   - Because the binding containers live inside `tilly_environ` itself,
 *     deleting a scope with `delete`/unique_ptr frees the containers but not
 *     the owned payloads inside their values.  Use
 *     tilly_environ_destroy()/tilly_frame_destroy() to release values.
 */

#include "internal.hpp"

#include "tilly/TillyEnviron.h"

#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace {

/* Releases every value owned by one scope and empties its containers.  The
 * scope object itself, its parent link, and its diagnostics pointer are left
 * untouched so this can be used before either `delete` or reuse. */
void release_bindings(tilly_environ_t &environ) noexcept {
    for (auto &entry : environ.order) {
        if (entry)
            tilly_value_destroy(&entry->value);
    }
    environ.order.clear();
    environ.index.clear();
}

/* Local-only probe; the public lookup walks the parent chain. */
tilly_binding_entry *find_local(tilly_environ_t &environ,
                                const std::string &name) noexcept {
    auto it = environ.index.find(name);
    if (it == environ.index.end())
        return nullptr;
    return it->second;
}

bool valid_name(tilly_string_t name) noexcept {
    return name.data != nullptr || name.size == 0;
}

tilly_status_t fail_named(tilly_diagnostics_t *diagnostics, const char *code,
                          tilly_status_t status, const char *format,
                          tilly_string_t name) {
    /* Names are byte slices, so render them with %.*s and clamp the length to
     * keep the diagnostic buffer bounded. */
    const size_t limit = name.size > 128 ? 128 : name.size;
    char buffer[384];
    std::snprintf(buffer, sizeof buffer, format, static_cast<int>(limit),
                  name.data ? name.data : "");
    if (diagnostics)
        tilly_diagnostics_error(diagnostics, code, tilly_span_t{}, "%s",
                                buffer);
    return status;
}

tilly_status_t fail_text(tilly_diagnostics_t *diagnostics, const char *code,
                         tilly_status_t status, const char *text) {
    if (diagnostics)
        tilly_diagnostics_error(diagnostics, code, tilly_span_t{}, "%s", text);
    return status;
}

/* Clones `value` into a fresh entry payload.  Kept separate so the exception
 * barrier is obvious at every call site. */
tilly_value_t clone_value(const tilly_value_t *value) {
    return tilly_value_clone(value);
}

} // namespace

tilly_binding_entry *tilly_environ::find(std::string_view name) {
    for (tilly_environ_t *scope = this; scope; scope = scope->parent) {
        auto it = scope->index.find(std::string(name));
        if (it != scope->index.end())
            return it->second;
    }
    return nullptr;
}

const tilly_binding_entry *tilly_environ::find(std::string_view name) const {
    for (const tilly_environ_t *scope = this; scope; scope = scope->parent) {
        auto it = scope->index.find(std::string(name));
        if (it != scope->index.end())
            return it->second;
    }
    return nullptr;
}

extern "C" tilly_environ_t *tilly_environ_create(tilly_diagnostics_t *diagnostics) {
    try {
        auto environ = std::make_unique<tilly_environ_t>();
        environ->diagnostics = diagnostics;
        return environ.release();
    } catch (...) {
        return nullptr;
    }
}

extern "C" tilly_environ_t *tilly_environ_child(tilly_environ_t *parent,
                                                tilly_diagnostics_t *diagnostics) {
    if (!parent)
        return nullptr;
    try {
        auto environ = std::make_unique<tilly_environ_t>();
        environ->parent = parent;
        environ->diagnostics = diagnostics ? diagnostics : parent->diagnostics;
        return environ.release();
    } catch (...) {
        return nullptr;
    }
}

extern "C" void tilly_environ_destroy(tilly_environ_t *environ) {
    if (!environ)
        return;
    /* The parent is borrowed and is deliberately left alone. */
    release_bindings(*environ);
    delete environ;
}

extern "C" tilly_environ_t *tilly_environ_parent(const tilly_environ_t *environ) {
    return environ ? environ->parent : nullptr;
}

extern "C" size_t tilly_environ_depth(const tilly_environ_t *environ) {
    size_t depth = 0;
    for (const tilly_environ_t *scope = environ; scope; scope = scope->parent)
        ++depth;
    return depth;
}

extern "C" size_t tilly_environ_size(const tilly_environ_t *environ) {
    return environ ? environ->order.size() : 0;
}

extern "C" tilly_status_t tilly_environ_define(tilly_environ_t *environ,
                                               tilly_string_t name,
                                               const tilly_value_t *value,
                                               uint32_t flags,
                                               const char *type_name) {
    if (!environ || !value || !valid_name(name))
        return TILLY_INVALID_ARGUMENT;
    try {
        std::string key = tilly_detail::copy(name);
        if (find_local(*environ, key)) {
            return fail_named(environ->diagnostics, "tilly.environ.duplicate",
                              TILLY_REJECT,
                              "binding '%.*s' is already defined in this scope",
                              name);
        }

        auto entry = std::make_unique<tilly_binding_entry>();
        entry->name = key;
        if (type_name)
            entry->type_name = type_name;
        entry->flags = flags;
        entry->value = clone_value(value);

        /* Push first: if growing the vector throws, the entry is still owned
         * by the local unique_ptr and the index is untouched. */
        environ->order.push_back(std::move(entry));
        tilly_binding_entry *raw = environ->order.back().get();
        try {
            environ->index.emplace(key, raw);
        } catch (...) {
            /* Never leave a half-registered binding behind. */
            tilly_value_destroy(&raw->value);
            environ->order.pop_back();
            throw;
        }
        return TILLY_OK;
    } catch (...) {
        return fail_text(environ->diagnostics, "tilly.environ.memory",
                         TILLY_OUT_OF_MEMORY,
                         "out of memory while defining a binding");
    }
}

extern "C" tilly_status_t tilly_environ_assign(tilly_environ_t *environ,
                                               tilly_string_t name,
                                               const tilly_value_t *value) {
    if (!environ || !value || !valid_name(name))
        return TILLY_INVALID_ARGUMENT;
    try {
        std::string_view key = tilly_detail::as_view(name);
        tilly_binding_entry *found = environ->find(key);
        if (!found) {
            return fail_named(environ->diagnostics, "tilly.environ.missing",
                              TILLY_NOT_FOUND,
                              "cannot assign undefined binding '%.*s'", name);
        }
        if (found->flags & TILLY_BINDING_IMMUTABLE) {
            return fail_named(environ->diagnostics, "tilly.environ.immutable",
                              TILLY_REJECT,
                              "binding '%.*s' is immutable", name);
        }
        if (found->flags & TILLY_BINDING_READONLY) {
            return fail_named(environ->diagnostics, "tilly.environ.readonly",
                              TILLY_REJECT,
                              "binding '%.*s' is read-only", name);
        }

        tilly_value_t replacement = clone_value(value);
        tilly_value_destroy(&found->value);
        found->value = replacement;
        return TILLY_OK;
    } catch (...) {
        return fail_text(environ->diagnostics, "tilly.environ.memory",
                         TILLY_OUT_OF_MEMORY,
                         "out of memory while assigning a binding");
    }
}

extern "C" tilly_status_t tilly_environ_lookup(const tilly_environ_t *environ,
                                               tilly_string_t name,
                                               tilly_value_t *out) {
    if (!environ || !out || !valid_name(name))
        return TILLY_INVALID_ARGUMENT;
    try {
        const tilly_binding_entry *found =
            environ->find(tilly_detail::as_view(name));
        if (!found) {
            return fail_named(environ->diagnostics, "tilly.environ.missing",
                              TILLY_NOT_FOUND, "undefined binding '%.*s'",
                              name);
        }
        /* The caller owns `out` and promised it is zeroed or destroyed; we
         * overwrite it without touching its previous contents. */
        *out = tilly_value_clone(&found->value);
        return TILLY_OK;
    } catch (...) {
        return fail_text(environ->diagnostics, "tilly.environ.memory",
                         TILLY_OUT_OF_MEMORY,
                         "out of memory while reading a binding");
    }
}

extern "C" const tilly_value_t *tilly_environ_peek(const tilly_environ_t *environ,
                                                   tilly_string_t name) {
    if (!environ || !valid_name(name))
        return nullptr;
    try {
        const tilly_binding_entry *found =
            environ->find(tilly_detail::as_view(name));
        return found ? &found->value : nullptr;
    } catch (...) {
        return nullptr;
    }
}

extern "C" int tilly_environ_contains(const tilly_environ_t *environ,
                                      tilly_string_t name) {
    return tilly_environ_peek(environ, name) ? 1 : 0;
}

extern "C" tilly_status_t tilly_environ_remove(tilly_environ_t *environ,
                                               tilly_string_t name) {
    if (!environ || !valid_name(name))
        return TILLY_INVALID_ARGUMENT;
    try {
        std::string key = tilly_detail::copy(name);
        tilly_binding_entry *found = find_local(*environ, key);
        if (!found) {
            return fail_named(environ->diagnostics, "tilly.environ.missing",
                              TILLY_NOT_FOUND,
                              "binding '%.*s' is not defined in this scope",
                              name);
        }
        if (found->flags & TILLY_BINDING_IMMUTABLE) {
            return fail_named(environ->diagnostics, "tilly.environ.immutable",
                              TILLY_REJECT,
                              "binding '%.*s' is immutable", name);
        }

        /* Release the payload before the entry object goes away. */
        tilly_value_destroy(&found->value);
        environ->index.erase(key);
        for (auto it = environ->order.begin(); it != environ->order.end(); ++it) {
            if (it->get() == found) {
                environ->order.erase(it);
                break;
            }
        }
        return TILLY_OK;
    } catch (...) {
        return fail_text(environ->diagnostics, "tilly.environ.memory",
                         TILLY_OUT_OF_MEMORY,
                         "out of memory while removing a binding");
    }
}

extern "C" tilly_status_t tilly_environ_info(const tilly_environ_t *environ,
                                             tilly_string_t name,
                                             tilly_binding_info_t *info) {
    if (!environ || !info || !valid_name(name))
        return TILLY_INVALID_ARGUMENT;
    try {
        const tilly_binding_entry *found =
            environ->find(tilly_detail::as_view(name));
        if (!found) {
            return fail_named(environ->diagnostics, "tilly.environ.missing",
                              TILLY_NOT_FOUND, "undefined binding '%.*s'",
                              name);
        }
        info->struct_size = sizeof(tilly_binding_info_t);
        /* Borrowed: valid until the binding is mutated or the scope dies. */
        info->name = tilly_detail::view(found->name);
        info->flags = found->flags;
        info->type_name =
            found->type_name.empty() ? nullptr : found->type_name.c_str();
        return TILLY_OK;
    } catch (...) {
        return fail_text(environ->diagnostics, "tilly.environ.memory",
                         TILLY_OUT_OF_MEMORY,
                         "out of memory while describing a binding");
    }
}

extern "C" int tilly_environ_entry(const tilly_environ_t *environ, size_t index,
                                   tilly_string_t *name,
                                   const tilly_value_t **value, uint32_t *flags) {
    if (!environ || index >= environ->order.size())
        return 0;
    const tilly_binding_entry &entry = *environ->order[index];
    if (name)
        *name = tilly_detail::view(entry.name);
    if (value)
        *value = &entry.value;
    if (flags)
        *flags = entry.flags;
    return 1;
}

extern "C" tilly_frame_t *tilly_frame_create(tilly_environ_t *globals,
                                             tilly_diagnostics_t *diagnostics) {
    try {
        auto frame = std::make_unique<tilly_frame_t>();
        frame->globals = globals;
        frame->diagnostics = diagnostics ? diagnostics
                                         : (globals ? globals->diagnostics
                                                    : nullptr);

        auto locals = std::make_unique<tilly_environ_t>();
        locals->parent = globals;
        locals->diagnostics = frame->diagnostics;
        frame->stack.push_back(std::move(locals));
        return frame.release();
    } catch (...) {
        return nullptr;
    }
}

extern "C" void tilly_frame_destroy(tilly_frame_t *frame) {
    if (!frame)
        return;
    /* Only the scopes this frame created; the global scope is borrowed. */
    for (auto &scope : frame->stack) {
        if (scope)
            release_bindings(*scope);
    }
    frame->stack.clear();
    frame->globals = nullptr;
    delete frame;
}

extern "C" tilly_environ_t *tilly_frame_locals(tilly_frame_t *frame) {
    if (!frame || frame->stack.empty())
        return nullptr;
    return frame->stack.back().get();
}

extern "C" tilly_status_t tilly_frame_push(tilly_frame_t *frame) {
    if (!frame)
        return TILLY_INVALID_ARGUMENT;
    try {
        auto scope = std::make_unique<tilly_environ_t>();
        scope->parent = frame->stack.empty() ? frame->globals
                                             : frame->stack.back().get();
        scope->diagnostics = frame->diagnostics;
        frame->stack.push_back(std::move(scope));
        return TILLY_OK;
    } catch (...) {
        return fail_text(frame->diagnostics, "tilly.environ.memory",
                         TILLY_OUT_OF_MEMORY,
                         "out of memory while pushing a frame scope");
    }
}

extern "C" tilly_status_t tilly_frame_pop(tilly_frame_t *frame) {
    if (!frame)
        return TILLY_INVALID_ARGUMENT;
    if (frame->stack.size() <= 1) {
        return fail_text(frame->diagnostics, "tilly.environ.frame", TILLY_REJECT,
                         "cannot pop the root scope of a frame");
    }
    auto scope = std::move(frame->stack.back());
    frame->stack.pop_back();
    if (scope)
        release_bindings(*scope);
    return TILLY_OK;
}

extern "C" size_t tilly_frame_depth(const tilly_frame_t *frame) {
    return frame ? frame->stack.size() : 0;
}
