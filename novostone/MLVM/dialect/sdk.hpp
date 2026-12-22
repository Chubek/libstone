#pragma once

#include <libmeta/MetaObject.hpp>

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace mlvm::dialect {

// Exact type names are dialect-defined; this SDK does not implement type
// inference, SSA, region bodies, or control-flow verification.
struct Operation {
    std::string name;
    std::vector<std::string> operands;
    std::vector<std::string> results;
    std::size_t regions = 0;
    std::size_t successors = 0;
    // Explicit, nonempty effect names. Use "pure" only on its own.
    std::vector<std::string> effects;
};

struct Instance {
    std::string name;
    std::vector<std::string> operands;
    std::vector<std::string> results;
    std::size_t regions = 0;
    std::size_t successors = 0;
};

class Dialect {
public:
    explicit Dialect(std::string name) : name_(std::move(name)) {
        if (name_.empty() || name_.find('.') != std::string::npos)
            throw std::invalid_argument("dialect name must be nonempty and contain no dot");
    }

    const std::string& name() const noexcept { return name_; }
    const std::vector<Operation>& operations() const noexcept { return operations_; }

    void add(Operation operation) {
        const auto prefix = name_ + ".";
        if (operation.name.compare(0, prefix.size(), prefix) != 0 ||
            operation.name.size() == prefix.size())
            throw std::invalid_argument("operation must have a qualified dialect name");
        if (find(operation.name)) throw std::invalid_argument("duplicate operation");
        check_names(operation.operands);
        check_names(operation.results);
        check_names(operation.effects);
        if (operation.effects.empty()) throw std::invalid_argument("effects must be explicit");
        if (operation.effects.size() != 1 &&
            std::find(operation.effects.begin(), operation.effects.end(), "pure") != operation.effects.end())
            throw std::invalid_argument("pure cannot be combined with effects");
        for (std::size_t i = 0; i < operation.effects.size(); ++i)
            if (std::find(operation.effects.begin(), operation.effects.begin() + i,
                          operation.effects[i]) != operation.effects.begin() + i)
                throw std::invalid_argument("duplicate effect");
        operations_.push_back(std::move(operation));
    }

    const Operation* find(const std::string& name) const noexcept {
        const auto it = std::find_if(operations_.begin(), operations_.end(),
                                     [&](const Operation& op) { return op.name == name; });
        return it == operations_.end() ? nullptr : &*it;
    }

    // Empty means success. A successful check is not full IR verification.
    std::string verify(const Instance& instance) const {
        const auto* op = find(instance.name);
        if (!op) return "unknown operation: " + instance.name;
        if (op->operands != instance.operands) return "operand signature mismatch";
        if (op->results != instance.results) return "result signature mismatch";
        if (op->regions != instance.regions) return "region count mismatch";
        if (op->successors != instance.successors) return "successor count mismatch";
        return {};
    }

    // Return a LibMeta object suitable for macro-time reflection. All strings
    // are atoms (not identifiers), so names cannot acquire lexical scopes.
    firestone::meta::MetaObject reflect(const std::string& name) const {
        using namespace firestone::meta;
        const auto* op = find(name);
        if (!op) throw std::invalid_argument("unknown operation: " + name);
        auto list = [](const std::vector<std::string>& values) {
            SyntaxList items;
            for (const auto& value : values) items.push_back(Syntax::atom(value));
            return Syntax::form("list", std::move(items));
        };
        auto id = [](const char* text) { return Syntax::identifier(text); };
        MetaClass schema(id("mlvm-operation"), {
            {id("name")}, {id("operands")}, {id("results")},
            {id("regions")}, {id("successors")}, {id("effects")}
        });
        return MetaObject(std::move(schema), {
            {id("name"), Syntax::atom(op->name)},
            {id("operands"), list(op->operands)},
            {id("results"), list(op->results)},
            {id("regions"), Syntax::atom(std::to_string(op->regions))},
            {id("successors"), Syntax::atom(std::to_string(op->successors))},
            {id("effects"), list(op->effects)}
        });
    }

private:
    static void check_names(const std::vector<std::string>& names) {
        for (const auto& name : names)
            if (name.empty()) throw std::invalid_argument("empty type or effect name");
    }
    std::string name_;
    std::vector<Operation> operations_;
};

} // namespace mlvm::dialect
