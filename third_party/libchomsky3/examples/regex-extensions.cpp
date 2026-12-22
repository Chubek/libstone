#include "chomsky3/regex_extensions.h"

#include <cstring>
#include <iostream>
#include <memory>

int main(int argc, char **argv) {
    std::unique_ptr<chomsky3_regex_extensions_t, decltype(&chomsky3_regex_extensions_free)>
        extensions(chomsky3_regex_extensions_new(), chomsky3_regex_extensions_free);
    if (!extensions) {
        return 2;
    }

    auto error = chomsky3_regex_extensions_define(extensions.get(), "digit", "[0-9]");
    if (error == CHOMSKY3_OK) {
        error = chomsky3_regex_extensions_define(extensions.get(), "date", "{digit}{4}-{digit}{2}-{digit}{2}");
    }
    if (error != CHOMSKY3_OK) {
        std::cerr << chomsky3_error_string(error) << '\n';
        return 2;
    }

    std::unique_ptr<chomsky3_pattern_t, decltype(&chomsky3_pattern_free)> pattern(
        chomsky3_regex_extensions_compile(extensions.get(), nullptr, "^{date}$",
                                          CHOMSKY3_TARGET_BYTECODE, CHOMSKY3_FLAG_NONE, &error),
        chomsky3_pattern_free);
    if (!pattern) {
        std::cerr << "Compilation failed (" << error << "): " << chomsky3_error_string(error) << '\n';
        return 2;
    }

    const char *input = argc > 1 ? argv[1] : "2026-12-20";
    bool matches = chomsky3_exec(pattern.get(), input, std::strlen(input), nullptr);
    std::cout << (matches ? "date-shaped\n" : "no match\n");
    return matches ? 0 : 1;
}
