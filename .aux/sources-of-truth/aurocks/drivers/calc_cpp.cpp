#include <iostream>
#include <string>
#include "calc.cpp"

int main(int argc, char **argv) {
    std::string text = argc > 1 ? argv[1] : "1+2*3";
    aurocks::Parser p;
    p.set_actions(
        [](int rule, const std::vector<aurocks::Value>& a) -> aurocks::Value {
            switch (rule) {
            case 1: return a[0] + a[2];
            case 2: return a[0] - a[2];
            case 4: return a[0] * a[2];
            case 5: return a[2] == 0 ? 0 : a[0] / a[2];
            case 9: return a[1];
            default: return a[0];
            }
        },
        [](int term, const char *s, std::size_t n) -> aurocks::Value {
            if (term == 0) return std::stoll(std::string(s, n));
            return 0;
        });
    auto r = p.parse(text);
    if (!r.ok) { std::cerr << r.error << "\n"; return 1; }
    std::cout << r.value << "\ntrees=" << r.trees
              << " ambiguous=" << r.ambiguous
              << " profile=" << aurocks::Parser::profile() << "\n";
    return 0;
}
