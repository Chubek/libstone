#include <ccamr/ccamr.hpp>
#include <iostream>
#include <iterator>
#include <string>

int main() {
    try {
        std::string source(std::istreambuf_iterator<char>(std::cin), {});
        auto value = ccamr::run(source);
        if (!value.is_string()) {
            std::cerr << "NeoTMG expects the CCAMR extension to return a string\n";
            return 2;
        }
        std::cout << *value.as_string();
        return std::cout ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << "CCAMR: " << e.what() << '\n';
        return 2;
    }
}
