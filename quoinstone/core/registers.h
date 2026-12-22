#ifndef DOMTEX_CORE_REGISTERS_H
#define DOMTEX_CORE_REGISTERS_H

#include <string>
#include <unordered_map>
#include <cstdint>
#include <variant>
#include <vector>
#include <optional>
#include <memory>

namespace domtex {

// Infinite registers — no 256-register limit

enum class RegisterKind {
    Count,      // Integer register
    Dimen,      // Dimension register (scaled points)
    Skip,       // Glue register
    Muskip,     // Math glue register
    Toks,       // Token list register
    Box,        // Box register
};

using RegisterValue = std::variant<int32_t, double, std::string>;

class RegisterSet {
public:
    RegisterSet();
    ~RegisterSet();

    // Allocate a new register of the given kind
    int allocate(RegisterKind kind);

    // Set a register value
    void set(RegisterKind kind, int index, const RegisterValue& value);

    // Get a register value
    RegisterValue get(RegisterKind kind, int index) const;

    // Named registers (e.g., \count0 = 42)
    void set_named(const std::string& name, RegisterKind kind, const RegisterValue& value);
    std::optional<RegisterValue> get_named(const std::string& name) const;

    // Count of allocated registers by kind
    int count(RegisterKind kind) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace domtex

#endif
