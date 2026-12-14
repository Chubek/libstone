#include <postscript/interpreter.hpp>
#include <iostream>
#include <iterator>
#include <exception>

int main() try {
    const std::string input(std::istreambuf_iterator<char>{std::cin}, {});
    const auto result = quoinstone::postscript::evaluate(input);
    if (!result.error.empty()) {
        std::cerr << result.error << " at byte " << result.offset << '\n';
        return 1;
    }
    std::cout << result.stack << '\n';
    return 0;
} catch (const std::exception& e) {
    std::cerr << "CCAMR: " << e.what() << '\n';
    return 2;
}
