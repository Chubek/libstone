#include <smtlib2/sygus.hpp>
#include <iostream>
#include <iterator>
#include <string>

int main(int argc, char **argv) try {
    if (argc != 3) throw std::invalid_argument("usage: sygus depth budget");
    auto depth = std::stoul(argv[1]), budget = std::stoul(argv[2]);
    if (depth < 1 || depth > 12 || budget < 1 || budget > 10000000)
        throw std::invalid_argument("invalid SyGuS limits");
    smtlib2::sygus::SearchLimits limits;
    limits.max_depth = depth;
    limits.max_terms = budget;
    limits.max_work = budget;
    std::string source(std::istreambuf_iterator<char>(std::cin), {});
    auto result = smtlib2::sygus::solve(source, limits);
    std::cout << result.work << ' ' << result.candidates << '\n'
              << smtlib2::sygus::render(result) << '\n';
    if (result.status != smtlib2::sygus::Status::solution) {
        std::cerr << result.reason << '\n';
        return 2;
    }
} catch(const std::exception& e) {
    std::cerr << "Demiurge SyGuS: " << e.what() << '\n';
    return 1;
}
