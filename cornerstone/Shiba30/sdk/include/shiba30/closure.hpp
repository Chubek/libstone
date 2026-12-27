#pragma once

#include <algorithm>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace shiba30::closure {

// Capture facts are supplied by the embedding language; Shiba30's C AST does
// not itself define closure semantics. Names are unique within one closure.
enum class capture_kind { value, reference };

struct capture {
    std::string name;
    capture_kind kind = capture_kind::value;
};

class captures {
    std::vector<capture> entries_;
public:
    // The returned vector is borrowed. Its elements follow vector
    // invalidation rules on insertion and removal.
    const std::vector<capture>& entries() const noexcept { return entries_; }
    // Successful mutations may invalidate pointers returned by find.
    const capture* find(std::string_view name) const noexcept {
        auto it = std::find_if(entries_.begin(), entries_.end(),
            [name](const capture& c) { return c.name == name; });
        return it == entries_.end() ? nullptr : &*it;
    }
    void add(capture c) {
        if (c.name.empty()) throw std::invalid_argument("empty capture name");
        if (find(c.name)) throw std::invalid_argument("duplicate capture name");
        entries_.push_back(std::move(c));
    }
    bool remove(std::string_view name) {
        auto it = std::find_if(entries_.begin(), entries_.end(),
            [name](const capture& c) { return c.name == name; });
        if (it == entries_.end()) return false;
        entries_.erase(it);
        return true;
    }
};

} // namespace shiba30::closure
