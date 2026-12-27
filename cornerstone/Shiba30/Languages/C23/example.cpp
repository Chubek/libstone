#include <shiba30/frontend.hpp>
#include <iostream>

int main() {
    using namespace shiba30::frontend;
    auto r = core_registry();
    profile strict;
    strict.name = "c23.checked";
    strict.base = "c23";
    strict.semantic_default = true;
    r.add_profile(std::move(strict));
    r.validate();
    auto t = r.compile("c23.checked", "int answer(void) { return 42; }", "answer.c");
    if (!t.ok()) {
        for (const auto& d : t.diagnostics().records())
            std::cerr << d.code << ": " << d.message << '\n';
        std::cerr << t.error() << '\n';
        return 1;
    }
    std::cout << t.output() << '\n';
    return t.semantic_status() == SH_SEMANTIC_CHECKED ? 0 : 1;
}
