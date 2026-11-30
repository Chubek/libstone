// Optional linewise REPL. Not installed and not part of Headstone::CCAMR.
//
// The task allowed us to use Firestone's LibDSL.hpp. That header is MIT, but it
// is C++20-only (lambda template arguments, concepts, remove_cvref_t) and this
// project's consumer contract is C++17; it does not compile with
// `g++ -std=c++17`. This bounded std::getline reader keeps the optional tool
// independent of any extra dependency and preserves the C++17 guarantee.
#include "tool_support.hpp"

#include <ccamr/ccamr.hpp>

#include <iostream>
#include <string>
#include <string_view>

int main() {
    ccamr::Limits limits;
    std::string line;
    std::cout << "ccamr linewise REPL; :quit to exit\n";
    while (true) {
        std::cout << "ccamr> " << std::flush;
        if (!std::getline(std::cin, line)) {
            std::cout << '\n';
            return 0;
        }
        if (line == ":quit" || line == ":q") return 0;
        if (line == ":help") {
            std::cout << "enter one expression or statement per line; :quit exits\n";
            continue;
        }
        if (line.size() > limits.source_bytes) {
            std::cout << "error: line exceeds source byte limit\n";
            continue;
        }
        try {
            const ccamr::Value result = ccamr::run(line, limits);
            std::cout << ccamr_tool::format_value(result) << '\n';
        } catch (const ccamr::Error& error) {
            std::cout << ccamr_tool::describe_error(error, "<repl>") << '\n';
        } catch (const std::exception& error) {
            std::cout << "ccamr: " << error.what() << '\n';
        }
    }
}
