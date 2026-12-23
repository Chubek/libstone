#pragma once

#include <shiba30/sdk.hpp>
#include <optional>
#include <vector>

namespace shiba30 {

// Explicitly supplied abstract storage objects. Object IDs are local to the
// table; different IDs denote disjoint storage, regardless of their names.
// This facility does not discover pointers or allocations.
class memory_objects {
public:
    using id_type = size_t;
    struct object {
        string name;
        std::optional<size_t> size;
    };
    struct region {
        // An absent object represents an unknown target.
        std::optional<id_type> object;
        std::optional<size_t> offset;
        std::optional<size_t> size;
    };
    enum class overlap { no, yes, unknown };

private:
    std::vector<object> objects;

public:
    id_type add(string name, std::optional<size_t> size = std::nullopt) {
        objects.push_back({std::move(name), size});
        return objects.size() - 1;
    }
    size_t count() const noexcept { return objects.size(); }
    const object& get(id_type id) const {
        if (id >= objects.size()) throw error("invalid memory object ID");
        return objects[id];
    }

    // Half-open byte ranges. Known out-of-bounds ranges are rejected rather
    // than being silently treated as valid accesses.
    void validate(const region& r) const {
        if (!r.object) return;
        const auto& obj = get(*r.object);
        if (!obj.size) return;
        const auto earliest_offset = r.offset.value_or(0);
        if (earliest_offset > *obj.size ||
            (r.size && *r.size > *obj.size - earliest_offset))
            throw error("memory region outside object");
    }
    overlap compare(const region& a, const region& b) const {
        validate(a);
        validate(b);
        if ((a.size && *a.size == 0) || (b.size && *b.size == 0))
            return overlap::no;
        if (!a.object || !b.object) return overlap::unknown;
        if (*a.object != *b.object) return overlap::no;
        if (!a.offset || !b.offset) return overlap::unknown;
        const bool a_first = *a.offset <= *b.offset;
        const auto& first = a_first ? a : b;
        const auto& second = a_first ? b : a;
        // A known earlier range can end before the later start even if the
        // later length is unknown. Subtraction avoids overflow for an object
        // of unknown extent, whose range end need not be representable.
        if (first.size && *second.offset - *first.offset >= *first.size)
            return overlap::no;
        return a.size && b.size ? overlap::yes : overlap::unknown;
    }
};

} // namespace shiba30
