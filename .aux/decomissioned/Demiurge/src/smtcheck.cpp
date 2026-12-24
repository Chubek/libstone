#include <smtlib2/smtlib2.hpp>
#include <iostream>
#include <iterator>
#include <string>

int main() try {
    std::string source(std::istreambuf_iterator<char>(std::cin), {});
    smtlib2::Session session;
    for (const auto& result : session.execute(source)) std::cout << result.text << '\n';
} catch(const std::exception& e) {
    std::cerr << "Demiurge SMT: " << e.what() << '\n';
    return 1;
}
