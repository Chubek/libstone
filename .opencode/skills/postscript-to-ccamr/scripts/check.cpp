// Execute a reviewed module and assertions in a fresh CCAMR VM.
#include <ccamr/ccamr.hpp>
#include <fstream>
#include <iterator>
#include <iostream>
#include <stdexcept>
#include <variant>

static std::string read_source(const char *path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error(std::string("cannot read ") + path);
    return {std::istreambuf_iterator<char>(input), {}};
}

int main(int argc, char **argv) try {
    if (argc != 4) throw std::runtime_error("usage: check operator module.lua assertions.lua");
    const auto source = read_source(argv[2]);
    const auto chunk = ccamr::parse(source);
    unsigned commands = 0, stacks = 0;
    for (const auto &d : chunk.directives) {
        if (d.name == "PSCommand") {
            if (d.target != "apply" || !d.has_statement || !d.value || *d.value != argv[1])
                throw std::runtime_error("wrong PSCommand target, attachment or value");
            ++commands;
        }
        if (d.name == "PSStack") {
            if (!d.value || d.value->find("->") == std::string::npos)
                throw std::runtime_error("expected a stack signature with ->");
            ++stacks;
        }
    }
    if (commands != 1 || !stacks)
        throw std::runtime_error("expected one PSCommand and at least one PSStack");
    // Pass the name as decimal escapes so even punctuation is data.
    std::string expected;
    for (unsigned char c : std::string(argv[1]))
        expected += "\\" + std::to_string(static_cast<unsigned>(c));
    const auto program = "local op = (function()\n" + source +
        "\nend)()\nassert(op.name == \"" + expected +
        "\" and type(op.apply) == 'function')\n" + read_source(argv[3]);
    ccamr::Limits limits;
    limits.instructions = 1000000;
    const auto result = ccamr::run(program, limits);
    const auto *ok = std::get_if<bool>(&result.storage());
    if (!ok || !*ok) throw std::runtime_error("assertion file must return true");
    std::cout << argv[1] << " passed\n";
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
