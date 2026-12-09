#pragma once
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace smtlib2 {
struct Position { std::size_t offset = 0, line = 1, column = 1; };
struct Span { Position begin, end; };
// `unspecified` remains for legacy producers which have not classified their
// errors; callers must not infer semantic or unsupported from that category.
enum class ErrorCategory { unspecified, lexical, syntax, resource_limit, semantic, unsupported };
class Error : public std::runtime_error {
public:
    Error(Span span, std::string message, ErrorCategory category = ErrorCategory::unspecified)
        : std::runtime_error(std::move(message)), span_(span), category_(category) {}
    const Span& span() const noexcept { return span_; }
    ErrorCategory category() const noexcept { return category_; }
private:
    Span span_;
    ErrorCategory category_;
};
// A successful check command can be inconclusive without raising an Error.
enum class UnknownCategory { resource_limit, unsupported, incomplete, validation_failed };
enum class UnknownBudget {
    none, referenced_bits, boolean_variables, boolean_encoding, boolean_check,
    bv_work, bv_expression, bv_depth, bv_gates, cnf_variables, cnf_literals,
    term_expansion, lia_work, proof_work
};

struct UnknownDiagnostic {
    explicit UnknownDiagnostic(UnknownCategory kind, UnknownBudget exhausted = UnknownBudget::none,
                               std::optional<std::size_t> ceiling = {}, std::string reason = {})
        : category(kind), budget(exhausted), limit(ceiling), backend_reason(std::move(reason)) {}

    UnknownCategory category;
    UnknownBudget budget = UnknownBudget::none;
    // The configured ceiling, not a count of the work performed. Absent when
    // the backend does not distinguish the individual limits of a phase.
    std::optional<std::size_t> limit;
    std::string backend_reason;
    // An SMT-LIB value, not the complete get-info response. Keep legacy BV
    // string reasons and the standard `incomplete` symbol for other checks.
    std::string wire_reason = "incomplete";
};

/// @implstring Diagnostics carry half-open byte spans and an explicit category.
/// Lexing and parsing classify lexical, syntax and resource-limit errors;
/// semantic and unsupported categories are available to later phases, but
/// legacy producers may still report unspecified. Source identifiers and
/// related spans are not retained.
}
