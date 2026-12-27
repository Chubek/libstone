#pragma once
#include <algorithm>
#include <limits>
#include <shiba30/target.hpp>
#include <shiba30/types.hpp>
namespace shiba30 {
struct layout {
    size_t size, alignment;
    std::vector<size_t> offsets{};
};
class data_layout {
    target abi;
    static size_t add(size_t a, size_t b) {
        if (b > std::numeric_limits<size_t>::max() - a)
            throw error("layout overflow");
        return a + b;
    }
    static size_t align(size_t n, size_t a) { return add(n, (a - n % a) % a); }

  public:
    explicit data_layout(target t = {}) : abi(t) {
        if (t.wide_alignment != 4 && t.wide_alignment != 8)
            throw error("unsupported wide alignment");
    }
    layout of(c_type t) const {
        size_t n = 0;
        if (t.pointers)
            n = abi.pointer_size();
        else
            switch (t.base) {
            case scalar_kind::boolean:
            case scalar_kind::character:
                n = 1;
                break;
            case scalar_kind::short_:
                n = 2;
                break;
            case scalar_kind::integer:
            case scalar_kind::float_:
                n = 4;
                break;
            case scalar_kind::long_:
                n = abi.long_size();
                break;
            case scalar_kind::long_long:
            case scalar_kind::double_:
                n = 8;
                break;
            default:
                throw error("incomplete or unknown type");
            }
        auto count = t.extent.value_or(1);
        if (!count || count > std::numeric_limits<size_t>::max() / n)
            throw error("invalid array extent");
        return {n * count, n == 8 ? abi.wide_alignment : n};
    }
    layout record(const std::vector<c_type> &fields, bool is_union = false) const {
        layout r{0, 1};
        for (auto f : fields) {
            auto l = of(f);
            auto offset = is_union ? 0 : align(r.size, l.alignment);
            r.offsets.push_back(offset);
            r.size = std::max(r.size, add(offset, l.size));
            r.alignment = std::max(r.alignment, l.alignment);
        }
        r.size = align(r.size, r.alignment);
        return r;
    }
};
} // namespace shiba30
