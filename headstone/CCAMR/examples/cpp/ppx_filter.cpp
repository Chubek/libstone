#include <ccamr/ccamr.hpp>

#include <iostream>
#include <string>
#include <utility>

int main() {
    // The CLI sends one S-expression on stdin. Reserve stdout for the
    // replacement document; write diagnostics to stderr.
    ccamr::StateOptions options;
    std::string document;
    for (char byte; std::cin.get(byte);) {
        if (document.size() == options.limits.source_bytes) {
            std::cerr << "PPX input exceeds the source byte limit\n";
            return 1;
        }
        document.push_back(byte);
    }
    if (!std::cin.eof()) return 1;

    ccamr::Engine engine(options);
    if (!engine.set_global("document", ccamr::Value(std::move(document))).ok()) return 1;
    const auto result = engine.eval(R"lua(
        local tree = ppx.parse(document)
        local rewritten = ppx.transform(tree, function(node)
            if node.tag == "integer" and node.children[1] == "41" then
                return ppx.node("integer", "42")
            end
        end)
        return ppx.emit(rewritten)
    )lua");
    if (!result.ok()) {
        std::cerr << result.message << '\n';
        return 1;
    }
    const auto* rewritten = result.value.as_string();
    if (!rewritten) return 1;
    std::cout << *rewritten;
    return std::cout ? 0 : 1;
}
