#pragma once

#include "value.hpp"
#include <memory>
#include <string>
#include <unordered_map>
#include <stdexcept>

namespace moonpie::runtime {

class RuntimeError : public std::runtime_error {
public:
    explicit RuntimeError(const std::string& message)
        : std::runtime_error(message) {}
};

// Environment for variable scoping
class Environment {
public:
    Environment() = default;
    explicit Environment(std::shared_ptr<Environment> parent) 
        : parent_(std::move(parent)) {}

    // Define a new variable in this scope
    void define(std::string name, LuaValue value) {
        values_[std::move(name)] = std::move(value);
    }

    // Check if variable exists in this scope or parent scopes
    [[nodiscard]] bool contains(const std::string& name) const {
        if (values_.contains(name)) {
            return true;
        }
        if (parent_) {
            return parent_->contains(name);
        }
        return false;
    }

    // Get variable value (searches parent scopes)
    [[nodiscard]] const LuaValue& get(const std::string& name) const {
        auto it = values_.find(name);
        if (it == values_.end()) {
            // Check parent scope
            if (parent_) {
                return parent_->get(name);
            }
            throw RuntimeError("undefined variable: " + name);
        }
        return it->second;
    }

    // Set existing variable (searches parent scopes)
    void set(const std::string& name, LuaValue value) {
        auto it = values_.find(name);
        if (it == values_.end()) {
            // Check parent scope
            if (parent_ && parent_->contains(name)) {
                parent_->set(name, std::move(value));
                return;
            }
            throw RuntimeError("undefined variable: " + name);
        }
        it->second = std::move(value);
    }

    [[nodiscard]] std::shared_ptr<Environment> parent() const {
        return parent_;
    }

    [[nodiscard]] size_t size() const {
        return values_.size();
    }

private:
    std::shared_ptr<Environment> parent_;
    std::unordered_map<std::string, LuaValue> values_;
};

} // namespace moonpie::runtime
