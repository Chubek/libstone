#pragma once
#include <optional>
#include <shiba30/sdk.hpp>
namespace shiba30 {
enum class scalar_kind {
    unknown,
    void_,
    boolean,
    character,
    short_,
    integer,
    long_,
    long_long,
    float_,
    double_
};
struct c_type {
    scalar_kind base = scalar_kind::unknown;
    unsigned pointers = 0;
    bool is_unsigned = false, read_only = false;
    std::optional<size_t> extent{};
    bool operator==(const c_type &) const = default;
    bool known() const { return base != scalar_kind::unknown; }
    bool integral() const {
        return !pointers && !extent && base >= scalar_kind::boolean &&
               base <= scalar_kind::long_long;
    }
    c_type address() const {
        if (extent)
            throw error("pointer to array not represented");
        auto t = *this;
        ++t.pointers;
        return t;
    }
    c_type element() const {
        auto t = *this;
        if (extent)
            t.extent.reset();
        else if (pointers)
            --t.pointers;
        else
            throw error("expected pointer or array");
        return t;
    }
};
inline c_type builtin_type(const std::vector<string> &words) {
    c_type t;
    unsigned longs = 0;
    for (auto &w : words) {
        if (w == "unsigned")
            t.is_unsigned = true;
        else if (w == "long")
            ++longs;
        else if (w == "const")
            t.read_only = true;
        else if (w == "int" || w == "signed") {
            if (!t.known())
                t.base = scalar_kind::integer;
        } else if (w == "short")
            t.base = scalar_kind::short_;
        else if (w == "char")
            t.base = scalar_kind::character;
        else if (w == "void")
            t.base = scalar_kind::void_;
        else if (w == "bool" || w == "_Bool")
            t.base = scalar_kind::boolean;
        else if (w == "float")
            t.base = scalar_kind::float_;
        else if (w == "double")
            t.base = scalar_kind::double_;
        else if (w != "static" && w != "extern" && w != "register" && w != "inline" &&
                 w != "typedef" && w != "volatile" && w != "constexpr")
            return {};
    }
    if (longs) {
        if (t.base == scalar_kind::double_ || longs > 2)
            return {};
        t.base = longs == 2 ? scalar_kind::long_long : scalar_kind::long_;
    }
    if (t.is_unsigned && !t.known())
        t.base = scalar_kind::integer;
    return t;
}
} // namespace shiba30
