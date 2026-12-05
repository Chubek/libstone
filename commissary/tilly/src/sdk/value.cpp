/* value.cpp - the Tilly dynamic value model.
 *
 * Values are plain C records so an embedder can copy them by value.  The only
 * owned resources are string bytes (malloc/free, flagged TILLY_VALUE_FLAG_OWNED)
 * and host values (released through the host supplied operations table).
 *
 * This translation unit also implements the small TillyCore.h string and
 * status helpers; they belong to the same ownership model and nothing else in
 * the SDK provides them.
 */
#include "internal.hpp"

#include "tilly/TillyCore.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

constexpr uint32_t kind_of(tilly_value_kind_t kind) { return static_cast<uint32_t>(kind); }

tilly_value_t nil_value() {
    tilly_value_t value{};
    value.kind = kind_of(TILLY_VALUE_NIL);
    return value;
}

/* Owned strings are released with free(), so allocate them with malloc.  The
 * trailing NUL is a convenience for embedders; the size field stays exact and
 * may describe embedded NUL bytes. */
char *copy_bytes(const char *data, size_t size, size_t *out_size) {
    if (size == static_cast<size_t>(-1)) return nullptr;
    char *buffer = static_cast<char *>(std::malloc(size + 1));
    if (!buffer) return nullptr;
    if (size != 0 && data) std::memcpy(buffer, data, size);
    buffer[size] = '\0';
    if (out_size) *out_size = size;
    return buffer;
}

int assign_owned(tilly_owned_string_t *out, const char *data, size_t size) {
    size_t written = 0;
    char *buffer = copy_bytes(data, size, &written);
    if (!buffer) {
        out->data = nullptr;
        out->size = 0;
        out->owned = 0;
        return 0;
    }
    out->data = buffer;
    out->size = written;
    out->owned = 1;
    return 1;
}

int assign_literal(tilly_owned_string_t *out, const char *text) {
    return assign_owned(out, text, text ? std::strlen(text) : 0);
}

void clear_owned(tilly_owned_string_t *out) {
    if (!out) return;
    out->data = nullptr;
    out->size = 0;
    out->owned = 0;
}

const char *host_type_name(const tilly_value_t *value) {
    if (value->ops && value->ops->type_name) {
        if (const char *name = value->ops->type_name(value->host))
            if (name[0] != '\0') return name;
    }
    return nullptr;
}

bool host_to_string(const tilly_value_t *value, void *host, tilly_owned_string_t *out) {
    if (!value->ops || !value->ops->to_string) return false;
    tilly_owned_string_t host_out{};
    if (!value->ops->to_string(host, &host_out)) {
        if (host_out.owned) tilly_owned_string_destroy(&host_out);
        return false;
    }
    if (!host_out.data) {
        if (host_out.owned) tilly_owned_string_destroy(&host_out);
        return false;
    }
    if (host_out.owned) {
        *out = host_out;
        return true;
    }
    const bool ok = assign_owned(out, host_out.data, host_out.size) != 0;
    return ok;
}

} // namespace

extern "C" {

const char *tilly_status_name(tilly_status_t status) {
    switch (status) {
    case TILLY_OK: return "ok";
    case TILLY_FAIL: return "fail";
    case TILLY_REJECT: return "reject";
    case TILLY_INVALID_ARGUMENT: return "invalid-argument";
    case TILLY_NOT_FOUND: return "not-found";
    case TILLY_OUT_OF_MEMORY: return "out-of-memory";
    case TILLY_LIMIT: return "limit";
    case TILLY_UNSUPPORTED: return "unsupported";
    case TILLY_IO: return "io";
    }
    return "unknown";
}

int tilly_string_equal(tilly_string_t a, tilly_string_t b) {
    if (a.size != b.size) return 0;
    if (a.size == 0) return 1;
    if (!a.data || !b.data) return 0;
    return std::memcmp(a.data, b.data, a.size) == 0 ? 1 : 0;
}

int tilly_string_equal_cstr(tilly_string_t a, const char *b) {
    if (!b) return a.size == 0 ? 1 : 0;
    const size_t size = std::strlen(b);
    if (a.size != size) return 0;
    if (size == 0) return 1;
    if (!a.data) return 0;
    return std::memcmp(a.data, b, size) == 0 ? 1 : 0;
}

void tilly_owned_string_destroy(tilly_owned_string_t *text) {
    if (!text) return;
    if (text->owned && text->data) std::free(text->data);
    text->data = nullptr;
    text->size = 0;
    text->owned = 0;
}

tilly_value_t tilly_value_nil(void) { return nil_value(); }

tilly_value_t tilly_value_bool(int value) {
    tilly_value_t result{};
    result.kind = kind_of(TILLY_VALUE_BOOL);
    result.as.boolean = value ? 1 : 0;
    return result;
}

tilly_value_t tilly_value_int(int64_t value) {
    tilly_value_t result{};
    result.kind = kind_of(TILLY_VALUE_INT);
    result.as.integer = value;
    return result;
}

tilly_value_t tilly_value_real(double value) {
    tilly_value_t result{};
    result.kind = kind_of(TILLY_VALUE_REAL);
    result.as.real = value;
    return result;
}

tilly_value_t tilly_value_string(tilly_string_t text, tilly_status_t *status) {
    tilly_value_t result{};
    const size_t size = text.data ? text.size : 0;
    char *buffer = copy_bytes(text.data, size, nullptr);
    if (!buffer) {
        if (status) *status = TILLY_OUT_OF_MEMORY;
        result.kind = kind_of(TILLY_VALUE_NIL);
        return result;
    }
    result.kind = kind_of(TILLY_VALUE_STRING);
    result.flags = TILLY_VALUE_FLAG_OWNED;
    result.as.string.data = buffer;
    result.as.string.size = size;
    if (status) *status = TILLY_OK;
    return result;
}

tilly_value_t tilly_value_string_cstr(const char *text, tilly_status_t *status) {
    const tilly_string_t slice{text, text ? std::strlen(text) : 0};
    return tilly_value_string(slice, status);
}

tilly_value_t tilly_value_handle(uint64_t value) {
    tilly_value_t result{};
    result.kind = kind_of(TILLY_VALUE_HANDLE);
    result.as.handle = value;
    return result;
}

tilly_value_t tilly_value_callable(void *value) {
    tilly_value_t result{};
    result.kind = kind_of(TILLY_VALUE_CALLABLE);
    result.as.callable = value;
    return result;
}

tilly_value_t tilly_value_host(void *host, const tilly_value_ops_t *ops) {
    tilly_value_t result{};
    result.kind = kind_of(TILLY_VALUE_HOST);
    result.host = host;
    result.ops = ops;
    return result;
}

tilly_value_t tilly_value_clone(const tilly_value_t *value) {
    if (!value) return nil_value();
    try {
        switch (value->kind) {
        case TILLY_VALUE_STRING: {
            if ((value->flags & TILLY_VALUE_FLAG_OWNED) == 0) return *value;
            const tilly_string_t text = value->as.string;
            char *buffer = copy_bytes(text.data, text.data ? text.size : 0, nullptr);
            if (!buffer) return nil_value();
            tilly_value_t result{};
            result.kind = kind_of(TILLY_VALUE_STRING);
            result.flags = TILLY_VALUE_FLAG_OWNED;
            result.as.string.data = buffer;
            result.as.string.size = text.data ? text.size : 0;
            return result;
        }
        case TILLY_VALUE_HOST: {
            if (value->ops && value->ops->clone) {
                tilly_value_t *cloned = value->ops->clone(value->host);
                if (!cloned) return nil_value();
                /* The clone container is host owned: the ABI has no release
                 * hook for it, so copy the record out and leave it to the
                 * host.  A null ops table falls back to a shallow copy. */
                return *cloned;
            }
            return *value;
        }
        default:
            return *value;
        }
    } catch (...) {
        return nil_value();
    }
}

void tilly_value_destroy(tilly_value_t *value) {
    if (!value) return;
    try {
        switch (value->kind) {
        case TILLY_VALUE_STRING:
            if (value->flags & TILLY_VALUE_FLAG_OWNED)
                std::free(const_cast<char *>(value->as.string.data));
            break;
        case TILLY_VALUE_HOST:
            if (value->ops && value->ops->destroy) value->ops->destroy(value->host);
            break;
        default:
            break;
        }
    } catch (...) {
        /* A host destructor must not strand the value in an owned state. */
    }
    *value = nil_value();
}

int tilly_value_is_nil(const tilly_value_t *value) {
    return (!value || value->kind == kind_of(TILLY_VALUE_NIL)) ? 1 : 0;
}

int tilly_value_is_truthy(const tilly_value_t *value) {
    if (!value) return 0;
    switch (value->kind) {
    case TILLY_VALUE_NIL: return 0;
    case TILLY_VALUE_BOOL: return value->as.boolean ? 1 : 0;
    default: return 1;
    }
}

int tilly_value_as_bool(const tilly_value_t *value, int *out) {
    if (!value || !out) return 0;
    try {
        if (value->kind == TILLY_VALUE_BOOL) {
            *out = value->as.boolean ? 1 : 0;
            return 1;
        }
        if (value->kind == TILLY_VALUE_HOST && value->ops && value->ops->to_boolean) {
            int converted = 0;
            if (!value->ops->to_boolean(value->host, &converted)) return 0;
            *out = converted ? 1 : 0;
            return 1;
        }
    } catch (...) {
        return 0;
    }
    return 0;
}

int tilly_value_as_int(const tilly_value_t *value, int64_t *out) {
    if (!value || !out) return 0;
    try {
        if (value->kind == TILLY_VALUE_INT) {
            *out = value->as.integer;
            return 1;
        }
        /* REAL is deliberately not narrowed: callers ask for the exact kind. */
        if (value->kind == TILLY_VALUE_HOST && value->ops && value->ops->to_integer) {
            int64_t converted = 0;
            if (!value->ops->to_integer(value->host, &converted)) return 0;
            *out = converted;
            return 1;
        }
    } catch (...) {
        return 0;
    }
    return 0;
}

int tilly_value_as_real(const tilly_value_t *value, double *out) {
    if (!value || !out) return 0;
    if (value->kind != TILLY_VALUE_REAL) return 0;
    /* INT is deliberately not widened: callers ask for the exact kind. */
    *out = value->as.real;
    return 1;
}

int tilly_value_as_string(const tilly_value_t *value, tilly_owned_string_t *out) {
    clear_owned(out);
    if (!value || !out) return 0;
    try {
        switch (value->kind) {
        case TILLY_VALUE_NIL:
            return assign_literal(out, "nil");
        case TILLY_VALUE_BOOL:
            return assign_literal(out, value->as.boolean ? "true" : "false");
        case TILLY_VALUE_INT: {
            char buffer[32];
            const int written = std::snprintf(buffer, sizeof buffer, "%lld",
                                              static_cast<long long>(value->as.integer));
            if (written < 0) return 0;
            const size_t size = static_cast<size_t>(written) < sizeof buffer
                                    ? static_cast<size_t>(written)
                                    : sizeof buffer - 1;
            return assign_owned(out, buffer, size);
        }
        case TILLY_VALUE_REAL: {
            char buffer[64];
            const int written = std::snprintf(buffer, sizeof buffer, "%g", value->as.real);
            if (written < 0) return 0;
            const size_t size = static_cast<size_t>(written) < sizeof buffer
                                    ? static_cast<size_t>(written)
                                    : sizeof buffer - 1;
            return assign_owned(out, buffer, size);
        }
        case TILLY_VALUE_STRING: {
            const tilly_string_t text = value->as.string;
            return assign_owned(out, text.data, text.data ? text.size : 0);
        }
        case TILLY_VALUE_HANDLE: {
            char buffer[32];
            const int written = std::snprintf(buffer, sizeof buffer, "%llu",
                                              static_cast<unsigned long long>(value->as.handle));
            if (written < 0) return 0;
            const size_t size = static_cast<size_t>(written) < sizeof buffer
                                    ? static_cast<size_t>(written)
                                    : sizeof buffer - 1;
            return assign_owned(out, buffer, size);
        }
        case TILLY_VALUE_CALLABLE: {
            void *host = value->host ? value->host : value->as.callable;
            if (host && host_to_string(value, host, out)) return 1;
            const char *name = host_type_name(value);
            return assign_literal(out, name ? name : "function");
        }
        case TILLY_VALUE_HOST: {
            if (host_to_string(value, value->host, out)) return 1;
            const char *name = host_type_name(value);
            return assign_literal(out, name ? name : "host");
        }
        default:
            break;
        }
    } catch (...) {
        clear_owned(out);
        return 0;
    }
    return assign_literal(out, "unknown");
}

const char *tilly_value_kind_name(const tilly_value_t *value) {
    if (!value) return "nil";
    switch (value->kind) {
    case TILLY_VALUE_NIL: return "nil";
    case TILLY_VALUE_BOOL: return "boolean";
    case TILLY_VALUE_INT: return "integer";
    case TILLY_VALUE_REAL: return "real";
    case TILLY_VALUE_STRING: return "string";
    case TILLY_VALUE_HANDLE: return "handle";
    case TILLY_VALUE_CALLABLE: return "function";
    case TILLY_VALUE_HOST: {
        try {
            if (const char *name = host_type_name(value)) return name;
        } catch (...) {
            /* fall through to the generic name */
        }
        return "host";
    }
    default:
        break;
    }
    return "unknown";
}

} // extern "C"
