#pragma once

#include "linking.hpp"

namespace mlvm::ilkern::detail::interop_lifetimes {

using interop_kernels::Node;
using interop_kernels::Text;

inline Value handle(Text kind, long long owner, long long id)
{
    auto value = object();
    put(value.get(), "kind", string(kind));
    put(value.get(), "context", integer(owner));
    put(value.get(), "id", integer(id));
    return value;
}

inline long long handle_id(Node value, Text kind, long long owner)
{
    if (text(get(value, "kind")) != kind || interop_kernels::nonnegative(value, "context") != owner)
        throw std::invalid_argument("handle does not belong to this interop context or kind");
    const auto id = interop_kernels::nonnegative(value, "id");
    if (!id)
        throw std::invalid_argument("invalid interop handle ID");
    return id;
}

inline long long allocate_id(long long &last)
{
    if (last == std::numeric_limits<long long>::max())
        throw std::runtime_error("interop handle ID capacity exhausted");
    return ++last;
}

inline Value interop_error(Text code, Text message)
{
    auto diagnostic = object();
    put(diagnostic.get(), "severity", string("error"));
    put(diagnostic.get(), "code", string(code));
    put(diagnostic.get(), "message", string(message));
    return diagnostic;
}

} // namespace mlvm::ilkern::detail::interop_lifetimes
