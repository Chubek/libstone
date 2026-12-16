#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace quoinstone::postscript {

namespace detail { struct OperatorAccess; }

/// Directive metadata for one executable PostScript name.
struct OperatorInfo {
    std::string name;
    std::vector<std::string> stack_effects; // One PSStack string per overload, in source order.
};

/// Owning snapshot, sorted by case-sensitive PostScript name.
class OperatorCatalog {
public:
    const std::vector<OperatorInfo>& entries() const noexcept { return entries_; }
    const OperatorInfo* find(std::string_view name) const noexcept;
    std::vector<OperatorInfo> complete(std::string_view prefix) const;

private:
    friend struct detail::OperatorAccess;
    std::vector<OperatorInfo> entries_;
};

/// Process-lifetime catalog of the linked interpreter's bundled operators.
const OperatorCatalog& builtin_operator_catalog();

/// Host-side collection of trusted CCAMR modules. Copies own independent source.
class OperatorRegistry {
public:
    /// Validate and copy a module. Throws std::invalid_argument on invalid source,
    /// metadata, or a duplicate in this registry. Built-in collisions are
    /// checked when the registry is used with the interpreter.
    void add(std::string_view trusted_source);
    OperatorCatalog catalog() const;

private:
    friend struct detail::OperatorAccess;
    struct Entry {
        OperatorInfo info;
        std::string source;
    };
    std::vector<Entry> entries_;
};

} // namespace quoinstone::postscript
