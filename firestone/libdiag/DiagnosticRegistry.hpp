#pragma once
#include "Diagnostic.hpp"

namespace firestone::diag {
struct DiagnosticDescriptor {
    DiagnosticCode code;
    Severity default_severity;
    std::string title, category, documentation;
};
class DiagnosticRegistry {
public:
    void add(DiagnosticDescriptor descriptor) {
        if (descriptor.code.empty() || descriptor.title.empty() || entries_.count(descriptor.code))
            throw std::invalid_argument("invalid or duplicate diagnostic descriptor");
        (void)severity_name(descriptor.default_severity);
        auto code = descriptor.code;
        entries_.emplace(std::move(code), std::move(descriptor));
    }
    const DiagnosticDescriptor* find(const DiagnosticCode& code) const {
        auto it = entries_.find(code);
        return it == entries_.end() ? nullptr : &it->second;
    }
    Diagnostic create(const DiagnosticCode& code, std::string message = {}, std::optional<SourceSpan> span = {}) const {
        const auto& entry = entries_.at(code);
        return {code, entry.default_severity, message.empty() ? entry.title : std::move(message), std::move(span)};
    }
private:
    std::map<DiagnosticCode, DiagnosticDescriptor> entries_;
};
} // namespace firestone::diag
