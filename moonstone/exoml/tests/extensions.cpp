#include <exoml/Extensions.hpp>
#include <stdexcept>
using namespace moonstone::exoml;

static void check(bool ok) {
    if (!ok) throw std::runtime_error("extension test failed");
}

// A small C subset: single declarations of int/char variables and pointers.
static std::vector<std::string> lex(std::string_view input) {
    std::vector<std::string> tokens;
    const auto letter = [](char c) {
        return c == '_' || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
    };
    for (std::size_t i = 0; i < input.size();) {
        auto start = i;
        char c = input[i++];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        if (!letter(c)) {
            tokens.emplace_back(1, c);
            continue;
        }
        while (i < input.size() && (letter(input[i]) || (input[i] >= '0' && input[i] <= '9')))
            ++i;
        auto word = input.substr(start, i - start);
        tokens.emplace_back(word == "int" || word == "char" ? word : "id");
    }
    return tokens;
}

int main(int argc, char **argv) {
    check(argc == 2);
    Interpreter vm;
    auto run = [&](const char *source) { return vm.execute(Parser(source).parse()).empty(); };
    {
        SharedLibrary library(argv[1]);
        library.bind<int, int, int>(vm, "Fixture:Add", "exoml_add");
        bool missing = false;
        try { library.bind<int>(vm, "Fixture:Missing", "missing_export"); }
        catch (const std::runtime_error &) { missing = true; }
        check(missing);
    }
    check(!run("X ~hatch! Fixture:Add(20,22);"));
    vm.enable_hatch(true);
    check(!run("X ~hatch! Fixture:Add(20,22);"));
    vm.allow_service("Fixture:Add");
    check(run("X ~hatch! Fixture:Add(20,22);"));
    check(std::get<std::int64_t>(vm.snapshot().at("X")) == 42);
    constexpr auto grammar = "decl = ('int' | 'char') '*'* 'id' ';';";
    bind_peg(vm, "C:Accept", grammar, lex);
    bind_peg(vm, "C:Parse", grammar, lex, [](std::string_view, const PegNode &root) -> Value {
        check(root.begin == 0 && root.end == 4 && !root.children.empty());
        return root.name;
    });
    check(run(R"(A ~get! C:Accept("int x;"); B ~get! C:Accept("int x; y");)"));
    check(std::get<bool>(vm.snapshot().at("A")) && !std::get<bool>(vm.snapshot().at("B")));
    check(run(R"(C ~get! C:Parse("char *p;");)"));
    check(std::get<std::string>(vm.snapshot().at("C")) == "decl");
    check(!run(R"(D ~get! C:Parse("char *;");)"));
}
