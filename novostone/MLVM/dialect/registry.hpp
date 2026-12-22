#pragma once

#include "registry.h"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace mlvm::dialect {

struct OperationSchema {
    std::string name;
    std::vector<std::string> operands;
    std::vector<std::string> results;
    std::size_t regions = 0;
    std::size_t successors = 0;
    std::vector<std::string> effects;
};

struct DialectSchema {
    std::string namespace_name;
    std::vector<OperationSchema> operations;
};

struct OperationInstance {
    std::string name;
    std::vector<std::string> operands;
    std::vector<std::string> results;
    std::size_t regions = 0;
    std::size_t successors = 0;
};

class Registry {
public:
    Registry();
    Registry(Registry&&) noexcept = default;
    Registry& operator=(Registry&&) noexcept = default;

    // Copies the schema. Throws std::invalid_argument on an invalid or
    // duplicate descriptor, and std::bad_alloc on allocation failure.
    void add(const DialectSchema& schema);

    // Borrowed views follow the C API's lifetime rules.
    const mlvm_dialect_descriptor* find_dialect(const std::string& namespace_name) const noexcept;
    const mlvm_dialect_operation* find(const std::string& qualified_name) const noexcept;

    // An empty string indicates that the instance matches its signature.
    std::string verify(const OperationInstance& instance) const;

    // Borrow the underlying registry for use by C callers and adapters.
    mlvm_dialect_registry* native_handle() noexcept { return registry_.get(); }
    const mlvm_dialect_registry* native_handle() const noexcept { return registry_.get(); }

private:
    struct Deleter {
        void operator()(mlvm_dialect_registry* registry) const noexcept {
            mlvm_dialect_registry_free(registry);
        }
    };
    std::unique_ptr<mlvm_dialect_registry, Deleter> registry_;
};

} // namespace mlvm::dialect
