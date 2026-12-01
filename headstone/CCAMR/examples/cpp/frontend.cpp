#include <ccamr/ccamr.hpp>

#include <cstdint>
#include <iostream>
#include <string_view>
#include <variant>

int main() {
    constexpr std::string_view source = R"lua(
        {!Inspect#answer}
        local answer: Int64 = 42
        return answer
    )lua";
    const auto chunk = ccamr::parse(source);
    ccamr::typing::check(chunk);

    const auto& binding = chunk.body.statements.front()->get<ccamr::LocalStmt>()->names.front();
    std::cout << binding.name << ": " << binding.type_hint->name
              << ", directive: " << chunk.directives.front().name << '\n';

    // The hints survive even without semantic annotation mode. Enable both
    // options here for tools that also want reference information and spans.
    ccamr::sexpr::Options options;
    options.format = ccamr::sexpr::Format::json;
    options.semantic = true;
    options.spans = true;
    ccamr::sexpr::StringSink buffer;
    ccamr::sexpr::serialize_to(buffer, chunk, options);
    std::cout << buffer.str() << '\n';

    const auto emitted = ccamr::sexpr::emit_source(buffer.str(), options.format);
    if (!emitted.ok) {
        std::cerr << emitted.error << '\n';
        return 1;
    }
    const auto value = ccamr::VM{}.execute(ccamr::compile_checked(emitted.source));
    std::cout << "Round-trip result: " << std::get<std::int64_t>(value.storage()) << '\n';
}
