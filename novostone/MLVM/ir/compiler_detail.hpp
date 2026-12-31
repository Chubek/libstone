#ifndef MLVM_ILKERN_DETAIL_HPP
#define MLVM_ILKERN_DETAIL_HPP

#include "../kernel.h"

#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace mlvm::ilkern::detail {

struct Delete {
    void operator()(mlvm_k_value *value) const noexcept { mlvm_k_free(value); }
};
using Value = std::unique_ptr<mlvm_k_value, Delete>;

class Unavailable : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

inline Value owned(mlvm_k_value *value)
{
    if (!value)
        throw std::bad_alloc();
    return Value(value);
}

inline Value clone(const mlvm_k_value *value)
{
    return owned(value ? mlvm_k_clone(value) : mlvm_k_new(MLVM_K_NULL));
}

inline Value object() { return owned(mlvm_k_new(MLVM_K_OBJECT)); }
inline Value array() { return owned(mlvm_k_new(MLVM_K_ARRAY)); }
inline Value integer(long long value) { return owned(mlvm_k_integer(value)); }
inline Value boolean(bool value) { return owned(mlvm_k_bool(value)); }

inline Value string(std::string_view value)
{
    if (value.find('\0') != std::string_view::npos)
        throw std::invalid_argument("MLVM strings cannot contain NUL bytes");
    return owned(mlvm_k_string(std::string(value).c_str()));
}

inline const mlvm_k_value *get(const mlvm_k_value *value, std::string_view key)
{
    if (value && value->kind == MLVM_K_OBJECT)
        for (size_t i = 0; i < value->as.object.len; ++i)
            if (key == value->as.object.keys[i])
                return value->as.object.values[i];
    return nullptr;
}

inline mlvm_k_value *get(mlvm_k_value *value, std::string_view key)
{
    return const_cast<mlvm_k_value *>(get(static_cast<const mlvm_k_value *>(value), key));
}

inline std::string_view text(const mlvm_k_value *value, std::string_view fallback = {})
{
    return value && value->kind == MLVM_K_STRING ? std::string_view(value->as.string) : fallback;
}

// ILKERN's as_list treats a non-null scalar or mapping as a singleton.
inline std::vector<const mlvm_k_value *> items(const mlvm_k_value *value)
{
    if (!value || value->kind == MLVM_K_NULL)
        return {};
    if (value->kind != MLVM_K_ARRAY)
        return {value};
    if (!value->as.array.len)
        return {};
    return {value->as.array.items, value->as.array.items + value->as.array.len};
}

inline void put(mlvm_k_value *target, std::string_view key, Value value)
{
    if (!target || target->kind != MLVM_K_OBJECT)
        throw std::invalid_argument("expected an object");
    if (key.find('\0') != std::string_view::npos)
        throw std::invalid_argument("MLVM keys cannot contain NUL bytes");
    if (!mlvm_k_object_set(target, std::string(key).c_str(), value.get()))
        throw std::bad_alloc();
    value.release();
}

inline void push(mlvm_k_value *target, Value value)
{
    if (!target || target->kind != MLVM_K_ARRAY)
        throw std::invalid_argument("expected an array");
    if (!mlvm_k_array_append(target, value.get()))
        throw std::bad_alloc();
    value.release();
}

inline const mlvm_k_value *data(const mlvm_k_value *payload)
{
    if (const auto *value = get(payload, "data"))
        return value;
    return payload;
}

// Match ensure_module: defaults at this level only. Preserve unknown fields
// and leave nested records to the kernel that consumes them.
inline Value module(const mlvm_k_value *value)
{
    auto result = value && value->kind == MLVM_K_OBJECT ? clone(value) : object();
    if (value && value->kind != MLVM_K_OBJECT && value->kind != MLVM_K_NULL)
        put(result.get(), "data", clone(value));
    for (const auto *key : {"functions", "globals", "declarations"})
        if (!get(result.get(), key))
            put(result.get(), key, array());
    return result;
}

using Executor = Value (*)(std::string_view, std::string_view,
                           const mlvm_k_value *, const mlvm_k_value *);
Value core(std::string_view, std::string_view, const mlvm_k_value *, const mlvm_k_value *);
Value analysis(std::string_view, std::string_view, const mlvm_k_value *, const mlvm_k_value *);
Value optimization(std::string_view, std::string_view, const mlvm_k_value *, const mlvm_k_value *);
Value lowering(std::string_view, std::string_view, const mlvm_k_value *, const mlvm_k_value *);
Value compute(std::string_view, std::string_view, const mlvm_k_value *, const mlvm_k_value *);
Value dialects(std::string_view, std::string_view, const mlvm_k_value *, const mlvm_k_value *);
Value frontend(std::string_view, std::string_view, const mlvm_k_value *, const mlvm_k_value *);
Value metaprogramming(std::string_view, std::string_view, const mlvm_k_value *, const mlvm_k_value *);
Value backend_bridge(std::string_view, std::string_view, const mlvm_k_value *, const mlvm_k_value *);

} // namespace mlvm::ilkern::detail

#endif
