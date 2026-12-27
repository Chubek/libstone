#pragma once

#include <shiba30/sdk.hpp>
#include <map>
#include <optional>
#include <utility>

namespace shiba30 {

// Client-supplied type annotations for AST node IDs. This is not a view of
// Shiba30's internal semantic analysis: the C ABI does not expose its types.
// IDs belong to one translation; clear the map when starting another one and
// update annotations after rewriting nodes. Type spellings are opaque strings.
class typemap {
    std::map<sh_id, string> types;

public:
    void set(sh_id id, string type) {
        if (id == SH_NONE) throw error("invalid node ID");
        types.insert_or_assign(id, std::move(type));
    }

    // Return an owned copy, or nullopt when no annotation was supplied.
    std::optional<string> get(sh_id id) const {
        auto it = types.find(id);
        if (it == types.end()) return std::nullopt;
        return it->second;
    }

    bool contains(sh_id id) const { return types.contains(id); }
    bool erase(sh_id id) { return types.erase(id) != 0; }
    void clear() noexcept { types.clear(); }
    size_t size() const noexcept { return types.size(); }
    bool empty() const noexcept { return types.empty(); }
};

} // namespace shiba30
