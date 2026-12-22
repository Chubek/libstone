#include "registry.hpp"

#include <deque>
#include <map>
#include <new>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {

using std::string_view;

// Each stored descriptor owns every string and array referenced by its C
// views. Appending to the deques preserves addresses already in those views.
struct StoredDialect {
    std::deque<std::string> strings;
    std::deque<std::vector<const char*>> name_lists;
    std::vector<mlvm_dialect_operation> operations;
    std::map<string_view, std::size_t> operation_indices;
    mlvm_dialect_descriptor descriptor{};

    const char* copy_string(const char* text) {
        return strings.emplace_back(text).c_str();
    }

    mlvm_dialect_names copy_names(mlvm_dialect_names names) {
        if (!names.count) return {};
        auto& copy = name_lists.emplace_back();
        copy.reserve(names.count);
        for (std::size_t i = 0; i < names.count; ++i)
            copy.push_back(copy_string(names.items[i]));
        return {copy.data(), copy.size()};
    }
};

bool valid_text(const char* text) {
    return text && *text;
}

bool valid_names(mlvm_dialect_names names) {
    if (names.count && !names.items) return false;
    for (std::size_t i = 0; i < names.count; ++i)
        if (!valid_text(names.items[i])) return false;
    return true;
}

bool equal_names(mlvm_dialect_names expected, mlvm_dialect_names actual) {
    if (expected.count != actual.count) return false;
    for (std::size_t i = 0; i < expected.count; ++i)
        if (string_view(expected.items[i]) != actual.items[i]) return false;
    return true;
}

mlvm_dialect_status report(const char** diagnostic, mlvm_dialect_status status,
                           const char* message = nullptr) {
    if (diagnostic) *diagnostic = message;
    return status;
}

const char* check_effects(mlvm_dialect_names effects) {
    if (!effects.count || !valid_names(effects))
        return "effects must be explicit and nonempty";
    std::set<string_view> names;
    for (std::size_t i = 0; i < effects.count; ++i) {
        if (effects.count != 1 && string_view(effects.items[i]) == "pure")
            return "pure cannot be combined with effects";
        if (!names.insert(effects.items[i]).second)
            return "duplicate effect";
    }
    return nullptr;
}

bool contains_nul(const std::string& text) {
    return text.find('\0') != std::string::npos;
}

const char* input_string(const std::string& text) {
    if (contains_nul(text))
        throw std::invalid_argument("dialect names, types and effects cannot contain NUL bytes");
    return text.c_str();
}

// Owns pointer arrays built from C++ input strings for one C ABI call.
class InputNames {
public:
    mlvm_dialect_names view(const std::vector<std::string>& values) {
        if (values.empty()) return {};
        auto& items = lists_.emplace_back();
        items.reserve(values.size());
        for (const auto& value : values) items.push_back(input_string(value));
        return {items.data(), items.size()};
    }

private:
    std::deque<std::vector<const char*>> lists_;
};

} // namespace

struct mlvm_dialect_registry {
    std::map<string_view, std::unique_ptr<StoredDialect>> dialects;
};

mlvm_dialect_registry* mlvm_dialect_registry_create(void) {
    try {
        return new mlvm_dialect_registry;
    } catch (const std::bad_alloc&) {
        return nullptr;
    }
}

void mlvm_dialect_registry_free(mlvm_dialect_registry* registry) {
    delete registry;
}

mlvm_dialect_status mlvm_dialect_registry_register(
    mlvm_dialect_registry* registry, const mlvm_dialect_descriptor* descriptor,
    const char** diagnostic) {
    if (!registry || !descriptor || !valid_text(descriptor->namespace_name))
        return report(diagnostic, MLVM_DIALECT_INVALID, "registry and a nonempty namespace are required");
    const string_view namespace_name = descriptor->namespace_name;
    if (namespace_name.find('.') != string_view::npos)
        return report(diagnostic, MLVM_DIALECT_INVALID, "namespace must not contain a dot");
    if (descriptor->operation_count && !descriptor->operations)
        return report(diagnostic, MLVM_DIALECT_INVALID, "operation array is missing");
    if (registry->dialects.find(namespace_name) != registry->dialects.end())
        return report(diagnostic, MLVM_DIALECT_DUPLICATE, "namespace is already registered");

    try {
        auto stored = std::make_unique<StoredDialect>();
        stored->operations.reserve(descriptor->operation_count);
        for (std::size_t i = 0; i < descriptor->operation_count; ++i) {
            const auto& operation = descriptor->operations[i];
            if (!valid_text(operation.name))
                return report(diagnostic, MLVM_DIALECT_INVALID, "operation name is required");
            const string_view name = operation.name;
            const auto separator = name.find('.');
            if (separator == string_view::npos || separator + 1 == name.size() ||
                name.substr(0, separator) != namespace_name)
                return report(diagnostic, MLVM_DIALECT_INVALID, "operation must be qualified by its namespace");

            const char* stored_name = stored->copy_string(operation.name);
            if (!stored->operation_indices.emplace(stored_name, i).second)
                return report(diagnostic, MLVM_DIALECT_DUPLICATE, "duplicate operation");
            if (!valid_names(operation.operands) || !valid_names(operation.results))
                return report(diagnostic, MLVM_DIALECT_INVALID, "operand and result type names must be nonempty");
            if (const char* error = check_effects(operation.effects))
                return report(diagnostic, MLVM_DIALECT_INVALID, error);

            stored->operations.push_back({
                stored_name, stored->copy_names(operation.operands),
                stored->copy_names(operation.results), operation.regions,
                operation.successors, stored->copy_names(operation.effects)
            });
        }
        stored->descriptor = {stored->copy_string(descriptor->namespace_name),
                              stored->operations.data(), stored->operations.size()};
        const string_view key = stored->descriptor.namespace_name;
        registry->dialects.emplace(key, std::move(stored));
        return report(diagnostic, MLVM_DIALECT_OK);
    } catch (const std::bad_alloc&) {
        return report(diagnostic, MLVM_DIALECT_NO_MEMORY, "could not allocate dialect schema");
    } catch (const std::length_error&) {
        return report(diagnostic, MLVM_DIALECT_NO_MEMORY, "dialect schema exceeds storage limits");
    }
}

const mlvm_dialect_descriptor* mlvm_dialect_registry_find_dialect(
    const mlvm_dialect_registry* registry, const char* namespace_name) {
    if (!registry || !valid_text(namespace_name)) return nullptr;
    const auto found = registry->dialects.find(namespace_name);
    return found == registry->dialects.end() ? nullptr : &found->second->descriptor;
}

const mlvm_dialect_operation* mlvm_dialect_registry_find_operation(
    const mlvm_dialect_registry* registry, const char* qualified_name) {
    if (!registry || !valid_text(qualified_name)) return nullptr;
    const string_view name = qualified_name;
    const auto separator = name.find('.');
    if (separator == string_view::npos) return nullptr;
    const auto dialect = registry->dialects.find(name.substr(0, separator));
    if (dialect == registry->dialects.end()) return nullptr;
    const auto& stored = *dialect->second;
    const auto op = stored.operation_indices.find(name);
    return op == stored.operation_indices.end() ? nullptr : &stored.operations[op->second];
}

mlvm_dialect_status mlvm_dialect_registry_verify(
    const mlvm_dialect_registry* registry, const mlvm_dialect_instance* instance,
    const char** diagnostic) {
    if (!registry || !instance || !valid_text(instance->name))
        return report(diagnostic, MLVM_DIALECT_INVALID, "registry and a named operation instance are required");
    if (!valid_names(instance->operands) || !valid_names(instance->results))
        return report(diagnostic, MLVM_DIALECT_INVALID, "operand and result type names must be nonempty");
    const auto* operation = mlvm_dialect_registry_find_operation(registry, instance->name);
    if (!operation)
        return report(diagnostic, MLVM_DIALECT_NOT_FOUND, "unknown operation");
    if (!equal_names(operation->operands, instance->operands))
        return report(diagnostic, MLVM_DIALECT_MISMATCH, "operand signature mismatch");
    if (!equal_names(operation->results, instance->results))
        return report(diagnostic, MLVM_DIALECT_MISMATCH, "result signature mismatch");
    if (operation->regions != instance->regions)
        return report(diagnostic, MLVM_DIALECT_MISMATCH, "region count mismatch");
    if (operation->successors != instance->successors)
        return report(diagnostic, MLVM_DIALECT_MISMATCH, "successor count mismatch");
    return report(diagnostic, MLVM_DIALECT_OK);
}

namespace mlvm::dialect {

Registry::Registry() : registry_(mlvm_dialect_registry_create()) {
    if (!registry_) throw std::bad_alloc();
}

void Registry::add(const DialectSchema& schema) {
    InputNames names;
    std::vector<mlvm_dialect_operation> operations;
    operations.reserve(schema.operations.size());
    for (const auto& operation : schema.operations) {
        operations.push_back({
            input_string(operation.name), names.view(operation.operands),
            names.view(operation.results), operation.regions,
            operation.successors, names.view(operation.effects)
        });
    }
    const mlvm_dialect_descriptor descriptor = {
        input_string(schema.namespace_name), operations.data(), operations.size()
    };
    const char* diagnostic = nullptr;
    const auto status = mlvm_dialect_registry_register(registry_.get(), &descriptor, &diagnostic);
    if (status == MLVM_DIALECT_NO_MEMORY) throw std::bad_alloc();
    if (status != MLVM_DIALECT_OK) throw std::invalid_argument(diagnostic);
}

const mlvm_dialect_descriptor* Registry::find_dialect(const std::string& namespace_name) const noexcept {
    return contains_nul(namespace_name) ? nullptr :
        mlvm_dialect_registry_find_dialect(registry_.get(), namespace_name.c_str());
}

const mlvm_dialect_operation* Registry::find(const std::string& qualified_name) const noexcept {
    return contains_nul(qualified_name) ? nullptr :
        mlvm_dialect_registry_find_operation(registry_.get(), qualified_name.c_str());
}

std::string Registry::verify(const OperationInstance& instance) const {
    try {
        InputNames names;
        const mlvm_dialect_instance input = {
            input_string(instance.name), names.view(instance.operands),
            names.view(instance.results), instance.regions, instance.successors
        };
        const char* diagnostic = nullptr;
        mlvm_dialect_registry_verify(registry_.get(), &input, &diagnostic);
        return diagnostic ? diagnostic : "";
    } catch (const std::invalid_argument& error) {
        return error.what();
    }
}

} // namespace mlvm::dialect
