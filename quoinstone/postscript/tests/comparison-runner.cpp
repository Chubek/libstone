#include <ccamr/ccamr.hpp>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <variant>

static std::string read(const char* path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error(std::string("cannot read ") + path);
    return {std::istreambuf_iterator<char>(in), {}};
}

int main(int argc, char** argv) try {
    if (argc != 4) throw std::runtime_error("usage: comparison-runner vm.lua operator.lua test.lua");
    const auto source = read(argv[2]);
    const auto chunk = ccamr::parse(source);
    const ccamr::Directive* command = nullptr;
    for (const auto& d : chunk.directives)
        if (d.name == "PSCommand") {
            if (command || d.target != "apply" || !d.value)
                throw std::runtime_error("invalid command directive");
            command = &d;
        }
    if (!command) throw std::runtime_error("missing command directive");
    bool attached = false;
    for (const auto& stmt : chunk.body.statements)
        if (const auto* fn = stmt->get<ccamr::LocalFunctionStmt>(); fn && fn->name == "apply")
            for (const auto* d : ccamr::directives_for_statement(chunk, *stmt))
                if (d == command) attached = true;
    if (!attached) throw std::runtime_error("command directive not attached");
    const auto program = "local new = (function()\n" + read(argv[1]) +
        "\nend)()\nlocal op = (function()\n" + source + "\nend)()\n" + read(argv[3]);
    ccamr::Limits limits;
    limits.instructions = 1000000;
    const auto result = ccamr::run(program, limits);
    const auto* ok = std::get_if<bool>(&result.storage());
    if (!ok || !*ok) throw std::runtime_error("comparison test did not return true");
    std::cout << *command->value << " passed\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
