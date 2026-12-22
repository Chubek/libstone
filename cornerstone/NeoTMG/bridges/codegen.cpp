#include <LibDSL.hpp>

#include <array>
#include <charconv>
#include <cstdint>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace {

constexpr std::size_t max_input = 256 * 1024;
constexpr std::size_t max_operations = 4096;

const std::vector<dsl::isa::SelectionRule> arithmetic_rules{
    {"(add ?a ?b)", "add", {"?a", "?b"}, 1},
    {"(sub ?a ?b)", "sub", {"?a", "?b"}, 1},
    {"(mul ?a ?b)", "mul", {"?a", "?b"}, 1},
    {"(sdiv ?a ?b)", "sdiv", {"?a", "?b"}, 1},
};

dsl::isa::Catalog amd64_catalog() {
    // LibDSL's full AMD64 catalog has no signed integer division tile.
    // This subset also keeps the bridge independent of runtime catalog paths.
    constexpr char source[] = R"isa(
arch amd64 {
}
op add {
    class = arithmetic;
    qbe_match = Kl;
    operands = rs1: reg(GPR), rs2: reg(GPR), rd: reg(GPR);
    two_address = commutative;
    syntax = "add{suffix} {rs2}, {rd}";
}
op sub {
    class = arithmetic;
    qbe_match = Kl;
    operands = rs1: reg(GPR), rs2: reg(GPR), rd: reg(GPR);
    two_address = ordered;
    syntax = "sub{suffix} {rs2}, {rd}";
}
op mul {
    class = arithmetic;
    qbe_match = Kl;
    operands = rs1: reg(GPR), rs2: reg(GPR), rd: reg(GPR);
    two_address = commutative;
    syntax = "imul{suffix} {rs2}, {rd}";
}
op sdiv {
    class = arithmetic;
    qbe_match = Kl;
    operands = rs1: reg(GPR), rs2: reg(GPR), rd: reg(GPR);
    two_address = ordered;
    syntax = "cqto\n  idiv{suffix} {rs2}";
}
)isa";
    dsl::isa::Catalog catalog;
    dsl::isa::Operation operation;
    std::istringstream lines(source);
    std::string line, section, bank;
    while (std::getline(lines, line))
        dsl::isa::parseLine(catalog, section, bank, operation, line);
    return catalog;
}

struct Definition {
    std::string operation;
    std::int64_t constant = 0;
    std::array<std::size_t, 2> sources{};
};

struct Program {
    std::vector<Definition> definitions;
    std::size_t result = 0;
};

template <typename Integer>
Integer decimal(std::string_view text, const char* error) {
    Integer result{};
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, result);
    if (parsed.ec != std::errc{} || parsed.ptr != end)
        throw std::runtime_error(error);
    return result;
}

void check_value_id(std::string_view text) {
    if (text.size() < 2 || text.front() != '%' ||
        text.find_first_not_of("0123456789", 1) != std::string_view::npos)
        throw std::runtime_error("expected SSA ID %<unsigned decimal>");
}

Program parse(std::istream& input) {
    Program program;
    std::unordered_map<std::string, std::size_t> values;
    bool returned = false;
    auto reference = [&](const std::string& text) {
        check_value_id(text);
        const auto found = values.find(text);
        if (found == values.end())
            throw std::runtime_error("undefined value " + text);
        return found->second;
    };

    std::string line;
    std::size_t line_number = 0;
    while (std::getline(input, line)) {
        ++line_number;
        try {
            std::istringstream tokens(line);
            std::string id, equals, first, second, extra;
            if (!(tokens >> id))
                continue;
            if (returned)
                throw std::runtime_error("unexpected input after return");
            if (id == "return") {
                if (!(tokens >> first) || tokens >> extra)
                    throw std::runtime_error("expected return %id");
                program.result = reference(first);
                returned = true;
                continue;
            }
            if (program.definitions.size() == max_operations)
                throw std::runtime_error("operation limit exceeded");

            Definition definition;
            check_value_id(id);
            if (!(tokens >> equals >> definition.operation >> first) || equals != "=")
                throw std::runtime_error("expected %id = operation operands");
            if (definition.operation == "const") {
                definition.constant = decimal<std::int64_t>(first, "invalid signed 64-bit constant");
            } else {
                if (definition.operation != "add" && definition.operation != "sub" &&
                    definition.operation != "mul" && definition.operation != "sdiv")
                    throw std::runtime_error("unknown operation " + definition.operation);
                if (first.back() != ',' || !(tokens >> second))
                    throw std::runtime_error("expected two SSA operands separated by comma and space");
                first.pop_back();
                definition.sources = {reference(first), reference(second)};
            }
            if (tokens >> extra)
                throw std::runtime_error("unexpected extra operand");
            if (!values.emplace(id, program.definitions.size()).second)
                throw std::runtime_error("duplicate definition " + id);
            program.definitions.push_back(std::move(definition));
        } catch (const std::runtime_error& error) {
            throw std::runtime_error("line " + std::to_string(line_number) + ": " + error.what());
        }
    }
    if (!returned)
        throw std::runtime_error("missing return");
    return program;
}

std::string value_atom(std::size_t index) {
    return "v" + std::to_string(index);
}

void emit_tile(std::ostream& out, const dsl::isa::Operation& operation) {
    // Every tile takes its first input in %rax (also its result) and its
    // second in %rcx. idiv additionally clobbers the caller-saved %rdx.
    out << "  ";
    for (const auto& part : operation.parts) {
        out << part.literal;
        if (part.role == "suffix")
            out << 'q';
        else if (part.role == "rs2")
            out << "%rcx";
        else if (part.role == "rd")
            out << "%rax";
    }
    out << '\n';
}

std::string generate(const Program& program) {
    const auto catalog = amd64_catalog();
    dsl::EGraph graph;
    std::vector<dsl::EClassId> names, inputs;
    std::vector<std::pair<dsl::EClassId, dsl::EClassId>> definitions;
    for (std::size_t i = 0; i < program.definitions.size(); ++i) {
        const auto& definition = program.definitions[i];
        const auto name = graph.add(value_atom(i));
        names.push_back(name);
        if (definition.operation == "const") {
            inputs.push_back(name);
            continue;
        }
        const auto term = graph.add("(" + definition.operation + " " +
                                    value_atom(definition.sources[0]) + " " +
                                    value_atom(definition.sources[1]) + ")");
        definitions.emplace_back(name, term);
    }
    // Create all the shallow terms before merging them with their SSA names.
    // Rebuilding once after these merges makes uses refer to the definitions.
    for (const auto& [name, term] : definitions)
        graph.unite(name, term);
    const auto plan = dsl::isa::selectInstructions(
        catalog, graph, names[program.result], "l", inputs, arithmetic_rules);

    std::unordered_map<dsl::EClassId, std::size_t> slots;
    for (std::size_t i = 0; i < names.size(); ++i)
        slots.try_emplace(graph.find(names[i]), i);
    auto slot = [&](dsl::EClassId value) {
        return "-" + std::to_string(8 * (slots.at(value) + 1)) + "(%rbp)";
    };

    const auto frame_size = (8 * names.size() + 15) / 16 * 16;
    std::ostringstream out;
    out << ".text\n"
        << ".globl neotmg_entry\n"
        << ".type neotmg_entry, @function\n"
        << "neotmg_entry:\n"
        << "  pushq %rbp\n"
        << "  movq %rsp, %rbp\n"
        << "  subq $" << frame_size << ", %rsp\n";
    for (std::size_t i = 0; i < names.size(); ++i) {
        const auto& definition = program.definitions[i];
        if (definition.operation == "const") {
            out << "  movabsq $" << definition.constant << ", %rax\n"
                << "  movq %rax, " << slot(graph.find(names[i])) << '\n';
        }
    }
    for (const auto& instruction : plan.instructions) {
        out << "  movq " << slot(instruction.sources.at(0)) << ", %rax\n"
            << "  movq " << slot(instruction.sources.at(1)) << ", %rcx\n";
        emit_tile(out, catalog.operations.at(instruction.operation));
        out << "  movq %rax, " << slot(instruction.result) << '\n';
    }
    out << "  movq " << slot(plan.root) << ", %rax\n"
        << "  leave\n"
        << "  ret\n"
        << ".size neotmg_entry, .-neotmg_entry\n"
        << ".section .note.GNU-stack,\"\",@progbits\n";
    return out.str();
}

} // namespace

int main(int argc, char**) {
    try {
        if (argc != 1)
            throw std::runtime_error("usage: neo-codegen < SSA-listing");
        std::string source(max_input + 1, '\0');
        std::cin.read(source.data(), source.size());
        if (std::cin.bad() || !std::cin.eof())
            throw std::runtime_error("could not read SSA input or input limit exceeded");
        source.resize(static_cast<std::size_t>(std::cin.gcount()));
        std::istringstream input(std::move(source));
        std::cout << generate(parse(input));
        return std::cout ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << "NeoTMG codegen: " << error.what() << '\n';
        return 2;
    }
}
