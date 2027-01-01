#pragma once

#include <p8code/p8code.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pascalp8 {

using p8code::Bytes;
using p8code::Module;

struct Diagnostic : p8code::Error {
    std::size_t line, column;
    std::string message;
    static constexpr std::size_t no_offset = std::string_view::npos;
    std::size_t begin, end;

    Diagnostic(std::size_t line, std::size_t column, const std::string& message,
               std::size_t begin = no_offset, std::size_t end = no_offset)
        : Error(std::to_string(line) + ":" + std::to_string(column) + ": " + message),
          line(line), column(column), message(message), begin(begin), end(end) {}
};

struct CompileOptions {
    std::string filename = "<input>";
    bool repair = false;
    bool rewrite = false; // Enable closed-expression rewrites in the AST and P8IR.
};

enum class Severity { info, note, warning, error, fatal };

struct Report {
    std::string code, message, file;
    Severity severity;
    std::size_t line, column;
    std::size_t begin, end; // Half-open byte range; no_offset when unavailable.
    std::string json; // LibDiag rendering, including any suggested edits.
};

struct FrontendResult {
    std::optional<p8code::Module> module;
    p8code::Bytes object;
    std::vector<std::string> stages;
    std::vector<Report> diagnostics;
    // Present only if an explicitly requested repair passed a fresh full run.
    std::optional<std::string> repaired_source;
    std::vector<Report> original_diagnostics;
};

FrontendResult translate(std::string_view source, const CompileOptions& options = {});
// Run frontend analysis and diagnostics without emitting a codefile.
FrontendResult lint(std::string_view source, const CompileOptions& options = {});
p8code::Module compile(std::string_view source);
p8code::Bytes compile_object(std::string_view source);

class Compiler {
    std::string source_;
public:
    explicit Compiler(std::string_view source) : source_(source) {}
    p8code::Module compile() { return pascalp8::compile(source_); }
};

} // namespace pascalp8
