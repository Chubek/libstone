#pragma once
#include "DiagnosticConsumer.hpp"
#include "DiagnosticDeduplication.hpp"
#include "DiagnosticPolicy.hpp"
#include "DiagnosticRegistry.hpp"

namespace firestone::diag {
enum class EmitResult { Accepted, Suppressed, Duplicate, Limit };
struct DiagnosticCounts {
    std::size_t accepted = 0, suppressed = 0, duplicates = 0, limited = 0, errors = 0;
};
class DiagnosticEngine {
public:
    explicit DiagnosticEngine(DiagnosticPolicy policy = {}) : policy_(std::move(policy)) {}
    DiagnosticRegistry& registry() { return registry_; }
    const DiagnosticRegistry& registry() const { return registry_; }
    const DiagnosticPolicy& policy() const { return policy_; }
    void set_policy(DiagnosticPolicy policy) { policy_ = std::move(policy); }
    void add_consumer(DiagnosticConsumer consumer) {
        if (!consumer) throw std::invalid_argument("empty diagnostic consumer");
        consumers_.push_back(std::move(consumer));
    }
    EmitResult emit(Diagnostic diagnostic) {
        if (diagnostic.code.empty() || diagnostic.message.empty()) throw std::invalid_argument("invalid diagnostic");
        (void)severity_name(diagnostic.severity);
        auto severity = policy_.classify(diagnostic);
        if (!severity) { ++counts_.suppressed; return EmitResult::Suppressed; }
        diagnostic.severity = *severity;
        (void)severity_name(*severity);
        if (policy_.deduplicate && contains_diagnostic(diagnostics_, diagnostic)) {
            ++counts_.duplicates; return EmitResult::Duplicate;
        }
        if (diagnostics_.size() >= policy_.maximum_reports) { ++counts_.limited; return EmitResult::Limit; }
        diagnostics_.push_back(diagnostic);
        ++counts_.accepted;
        if (*severity >= Severity::Error) ++counts_.errors;
        for (const auto& consumer : consumers_) consumer(diagnostic);
        return EmitResult::Accepted;
    }
    EmitResult report(const DiagnosticCode& code, std::string message = {}, std::optional<SourceSpan> span = {}) {
        return emit(registry_.create(code, std::move(message), std::move(span)));
    }
    const Diagnostics& diagnostics() const { return diagnostics_; }
    const DiagnosticCounts& counts() const { return counts_; }
    bool has_errors() const { return counts_.errors != 0; }
    void clear() { diagnostics_.clear(); counts_ = {}; }
private:
    DiagnosticPolicy policy_;
    DiagnosticRegistry registry_;
    Diagnostics diagnostics_;
    DiagnosticCounts counts_;
    std::vector<DiagnosticConsumer> consumers_;
};
} // namespace firestone::diag
