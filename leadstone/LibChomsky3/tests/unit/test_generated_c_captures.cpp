#if defined(__unix__) || defined(__APPLE__)

#include <catch2/catch_test_macros.hpp>
#include "chomsky3/chomsky3.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <memory>
#include <string>
#include <vector>

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    ~TemporaryDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

std::string shell_quote(const std::filesystem::path &path) {
    std::string quoted = "'";
    for (char ch : path.string()) {
        quoted += ch == '\'' ? "'\\''" : std::string(1, ch);
    }
    return quoted + "'";
}
}

TEST_CASE("Standalone generated C rolls back captures like the VM", "[regex][capture][codegen]") {
    const struct {
        const char *pattern;
        std::string input;
        bool matches;
    } cases[] = {
        {"^(?:(a)c|a)\\1$", "aa", false},
        {"(?:(a)x|b)\\1", "aba", false},
        {"^(a|\\1b)+$", "ab", false},
        {"^(a|b)+b\\1$", "aba", true},
        {"(a)\\1", "zaa", true},
        {"^(a?)\\1$", "", true},
        {"^(a)+a\\1$", std::string(100, 'a'), true},
        {"^(?=(?:(a)b|a))\\1$", "a", false},
        {"^(?!(a)b)\\1$", "a", false},
        {"^(?:(?!(a))|a)\\1$", "aa", false},
        {"^(?:(?=(a))b|a)\\1$", "aa", false},
        {"^(?=(?!(a)b)\\1)a$", "a", false},
        {"^(?=(?=(a)))\\1$", "a", true},
        {"^(?=(a)+a)\\1", std::string(160, 'a'), true},
    };

    std::string directory_template =
        (std::filesystem::temp_directory_path() / "chomsky3-generated-c-XXXXXX").string();
    REQUIRE(mkdtemp(directory_template.data()) != nullptr);
    const TemporaryDirectory directory{directory_template};
    const auto source_path = directory.path / "matcher.c";
    const auto executable_path = directory.path / "matcher";

    for (const auto &test : cases) {
        INFO(test.pattern);
        chomsky3_error_t error = CHOMSKY3_OK;
        std::unique_ptr<chomsky3_pattern_t, decltype(&chomsky3_pattern_free)> pattern(
            chomsky3_compile(nullptr, test.pattern, CHOMSKY3_TARGET_C_SOURCE,
                             CHOMSKY3_FLAG_NONE, &error),
            chomsky3_pattern_free);
        REQUIRE(error == CHOMSKY3_OK);
        REQUIRE(pattern != nullptr);

        chomsky3_match_t match{};
        bool matched = chomsky3_exec(pattern.get(), test.input.data(), test.input.size(), &match);
        size_t start = 0;
        size_t end = 0;
        if (matched && match.num_groups > 0) {
            start = static_cast<size_t>(match.groups[0].start - test.input.data());
            end = static_cast<size_t>(match.groups[0].end - test.input.data());
        }
        chomsky3_match_free(&match);
        REQUIRE(matched == test.matches);

        std::vector<char> source(65536);
        REQUIRE(chomsky3_generate_c(pattern.get(), source.data(), source.size()) == CHOMSKY3_OK);
        std::ofstream file(source_path);
        file << source.data()
             << "\nint main(void) {\n"
             << "    size_t start = (size_t)-1, end = (size_t)-1;\n"
             << "    bool matched = chomsky3_match(" << std::quoted(test.input) << ", "
             << test.input.size() << ", &start, &end);\n"
             << "    if (matched != " << (matched ? "true" : "false") << ") return 1;\n";
        if (matched) {
            file << "    if (start != " << start << " || end != " << end << ") return 2;\n";
        }
        file << "    return 0;\n}\n";
        file.close();
        REQUIRE(file.good());

        const std::string compile_command = "cc -std=c11 -Wall -Wextra -Wpedantic -Werror " +
            shell_quote(source_path) + " -o " + shell_quote(executable_path);
        REQUIRE(std::system(compile_command.c_str()) == 0);
        CHECK(std::system(shell_quote(executable_path).c_str()) == 0);
    }
}

#endif
