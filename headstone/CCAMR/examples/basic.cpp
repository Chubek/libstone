// Minimal consumer of the CCAMR umbrella header. Build with only
// `-Iinclude` and a C++17 compiler; no linked library is required.
#include <ccamr/ccamr.hpp>

#include <cstdint>
#include <iostream>
#include <string>
#include <variant>

int main() {
    using namespace ccamr;

    // Source goes through lexer -> parser -> semantic IR -> verified bytecode
    // -> reference interpreter.
    const Value answer = run("local t = {1, 2, 3}; return math.max(t[1], t[3]) * 14");
    if (const auto* integer = std::get_if<std::int64_t>(&answer.storage())) {
        std::cout << "value: " << *integer << '\n';
    }

    // Diagnostics carry exact source spans.
    try {
        (void)run("local x = 1;\nreturn )");
    } catch (const Error& error) {
        const Span where = error.where();
        std::cout << "error: " << error.what() << " (line " << where.begin.line
                  << ", column " << where.begin.column << ")\n";
    }

    // Explicit resource limits are enforced by every stage.
    Limits limits;
    limits.instructions = 1;
    try {
        (void)run("return 1 + 2", limits);
    } catch (const Error& error) {
        std::cout << "limit: " << error.what() << '\n';
    }

    // The embedding facade keeps state isolated and reports errors without
    // throwing.
    Engine engine;
    const EmbedResult embedded = engine.eval("return 6 * 7");
    if (const auto* integer = std::get_if<std::int64_t>(&embedded.value.storage())) {
        std::cout << "embedded: " << *integer << '\n';
    }

    // Backend status is a tested truth table, not a target enum.
    std::cout << "native amd64 available: "
              << (backend_status({Backend::native, Architecture::amd64, ""}).available
                      ? "true"
                      : "false")
              << '\n';
    return 0;
}
