#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <stdexcept>

namespace moonpie::runtime {

// Forward declaration
struct LuaValue;

// Lua Table implementation with hash table backend
class LuaTable {
public:
    LuaTable() = default;

    void set(const LuaValue& key, LuaValue value);
    [[nodiscard]] LuaValue get(const LuaValue& key) const;
    [[nodiscard]] size_t length() const;
    [[nodiscard]] bool empty() const { return data_.empty(); }
    [[nodiscard]] size_t size() const { return data_.size(); }

    // Iterator support for pairs/ipairs
    using iterator = std::unordered_map<std::string, LuaValue>::iterator;
    using const_iterator = std::unordered_map<std::string, LuaValue>::const_iterator;

    iterator begin() { return data_.begin(); }
    iterator end() { return data_.end(); }
    const_iterator begin() const { return data_.begin(); }
    const_iterator end() const { return data_.end(); }

    static std::string value_to_key(const LuaValue& value);

private:
    std::unordered_map<std::string, LuaValue> data_;
};

} // namespace moonpie::runtime
