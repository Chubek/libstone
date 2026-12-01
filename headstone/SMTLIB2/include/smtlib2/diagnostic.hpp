#pragma once
#include <cstddef>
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
/// @implstring Diagnostics carry half-open byte spans and an explicit category.
/// Lexing and parsing classify lexical, syntax and resource-limit errors;
/// semantic and unsupported categories are available to later phases, but
/// legacy producers may still report unspecified. Source identifiers and
/// related spans are not retained.
}
