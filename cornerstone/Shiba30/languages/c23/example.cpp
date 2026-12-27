#include <shiba30/frontend_manifest.hpp>
#include <iostream>

int main() {
    using namespace shiba30::frontend;
    auto r = standard_registry();
    profile strict;
    strict.name = "c23.checked";
    strict.base = "c23";
    strict.semantic_default = true;
    r.add_profile(std::move(strict));
    r.validate();
    auto t = r.compile("c23.checked", R"c(
#define WANT_ANSWER
#if __STDC_VERSION__ != 202311L
#error expected C23 preprocessing
#elifdef WANT_ANSWER
static_assert(6 * 7 == 42);
int answer(void) { return 42; }
#else
#error expected the answer declaration
#endif
)c", "answer.c");
    if (!t.ok()) {
        for (const auto& d : t.diagnostics().records())
            std::cerr << d.code << ": " << d.message << '\n';
        std::cerr << t.error() << '\n';
        return 1;
    }
    std::cout << t.output() << '\n';
    return t.semantic_status() == SH_SEMANTIC_CHECKED ? 0 : 1;
}
