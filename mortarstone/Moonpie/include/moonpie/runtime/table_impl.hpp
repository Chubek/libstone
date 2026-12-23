#pragma once

#include "value.hpp"
#include <unordered_map>
#include <string>

namespace moonpie::runtime {

// Lua Table implementation with hash table backend
class LuaTable {
public:
    LuaTable() = default;

    void set(const LuaValue& key, LuaValue value) {
        if (key.is_nil()) {
            throw std::runtime_error("table index is nil");
        }
        
        std::string key_str = value_to_key(key);
        if (value.is_nil()) {
            // Setting to nil removes the key
            data_.erase(key_str);
        } else {
            data_[key_str] = std::move(value);
        }
    }

    [[nodiscard]] LuaValue get(const LuaValue& key) const {
        if (key.is_nil()) {
            return LuaValue::make_nil();
        }
        
        std::string key_str = value_to_key(key);
        auto it = data_.find(key_str);
        if (it == data_.end()) {
            return LuaValue::make_nil();
        }
        return it->second;
    }

    // Lua length operator: count consecutive integer keys starting from 1
    [[nodiscard]] size_t length() const {
        size_t len = 0;
        while (true) {
            auto key = LuaValue::make_number(static_cast<double>(len + 1));
            if (get(key).is_nil()) {
                break;
            }
            ++len;
        }
        return len;
    }

    [[nodiscard]] bool empty() const {
        return data_.empty();
    }

    [[nodiscard]] size_t size() const {
        return data_.size();
    }

    // Iterator support for pairs/ipairs
    using iterator = std::unordered_map<std::string, LuaValue>::iterator;
    using const_iterator = std::unordered_map<std::string, LuaValue>::const_iterator;

    iterator begin() { return data_.begin(); }
    iterator end() { return data_.end(); }
    const_iterator begin() const { return data_.begin(); }
    const_iterator end() const { return data_.end(); }

    // Convert LuaValue to string key for hash map
    static std::string value_to_key(const LuaValue& value) {
        switch (value.type) {
        case LuaValue::Type::Nil:
            return "nil";
        case LuaValue::Type::Boolean:
            return value.as_boolean() ? "b:true" : "b:false";
        case LuaValue::Type::Number:
            return "n:" + std::to_string(value.as_number());
        case LuaValue::Type::String:
            return "s:" + value.as_string();
        case LuaValue::Type::Table:
            return "t:" + std::to_string(reinterpret_cast<uintptr_t>(value.as_table().get()));
        case LuaValue::Type::Function:
            return "f:" + std::to_string(reinterpret_cast<uintptr_t>(value.as_function().get()));
        }
        return "";
    }

private:
    std::unordered_map<std::string, LuaValue> data_;
};

} // namespace moonpie::runtime
