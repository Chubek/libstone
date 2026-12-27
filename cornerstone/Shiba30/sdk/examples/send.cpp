#include <shiba30/sdk.hpp>
#include <iostream>

int main() try {
    shiba30::session compiler;
    compiler.syntax({SH_STATEMENT, "send", "Send = 'send' '@id' ',' '@string' ';';", "send", 10, 5})
            .contract("send", 5, 5)
            .child("send", 1, "identifier")
            .child("send", 2, "punctuator", ",");
    auto tree = compiler.parse(R"(void notify(void) { send console, "hello"; })", "demo.c");
    auto sends = tree.find("send");
    for (auto id : sends) {
        auto call = tree.get(id);
        auto at = tree.locate(call.begin);
        std::cout << at.file << ':' << at.line << " sends to "
                  << tree.get(call.children.at(1)).text << '\n';
    }
    return sends.size() == 1 ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
