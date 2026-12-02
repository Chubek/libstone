#include <dynamo/ldynamo.hpp>
#include <dynamo/register_vm.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {

namespace fs = std::filesystem;

dynamo::Source read(const fs::path &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("cannot open " + path.string());
    return {path.string(), {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()}};
}

void check(bool condition, const char *description) {
    if (!condition)
        throw std::runtime_error(description);
}

dynamo::Project replace(dynamo::Project project, std::string_view from, std::string_view to) {
    auto &source = project.control.text;
    const auto offset = source.find(from);
    check(offset != std::string::npos && source.find(from, offset + from.size()) == std::string::npos,
          "fixture edit must match exactly once");
    source.replace(offset, from.size(), to);
    project.control.path = "register-vm-test.lua";
    return project;
}

void reject(const dynamo::Project &fixture, std::string_view from, std::string_view to,
            std::string_view message) {
    try {
        dynamo::build(replace(fixture, from, to));
    } catch (const std::runtime_error &error) {
        const std::string_view diagnostic(error.what());
        check(diagnostic.starts_with("register-vm-test.lua:") && diagnostic.find(message) != std::string_view::npos,
              error.what());
        return;
    }
    throw std::runtime_error("expected rejection: " + std::string(to));
}

void run(const fs::path &example) {
    const auto facets = example / "facets";
    const dynamo::Project fixture{"regvm", "register_vm", read(facets / "ir.regvm.lua"),
                                  {{"analysis", read(facets / "analysis.regvm.lua")}}};
    const auto model = dynamo::build(fixture);
    const auto *profile = model.register_vm_profile();
    check(profile && model.operation_count() == 0, "expected register VM declarations, not linear operations");
    check(profile->register_type == "RegVM.Reg" && profile->register_count == 256, "incorrect register declaration");
    check(profile->state == decltype(profile->state){{"registers", "array<256, Word>"},
                                                     {"memory", "MainMemory"}, {"pc", "addr<64, MainMemory>"}},
          "incorrect state declarations or order");
    check(profile->operations == std::vector<std::string>{"load", "store", "add", "sub", "branch", "call", "ret"},
          "incorrect operations or order");
    check(profile->register_state == "SSA" && profile->memory_state == "MemorySSA", "incorrect lifting states");
    check(profile->normalise == std::vector<std::string>{"register_aliases", "implicit_operands", "addressing_modes"},
          "incorrect normalisation declarations or order");
    check(profile->recover == std::vector<std::string>{"direct_branch_targets", "call_return_patterns", "stack_accesses"},
          "incorrect recovery declarations or order");
    check(model.find_facet("analysis", "analysis.regvm") != nullptr, "missing example analysis facet");

    const auto literal = dynamo::build(replace(fixture, "register = Reg,", "register = 'Other.Reg',"));
    check(literal.register_vm_profile() && literal.register_vm_profile()->register_type == "Other.Reg",
          "expected literal register type name");
    const auto other = dynamo::build({"graph", "graphical", {"graph.lua", "return {name='graph', kind='graphical'}"}, {}});
    check(other.register_vm_profile() == nullptr, "graphical model exposed a register VM profile");

    reject(fixture, "register = Reg,", "extra = 'x', register = Reg,", "unknown field 'extra'");
    reject(fixture, "register = Reg,", "", "missing required field 'register'");
    reject(fixture, "register = Reg,", "register = compute_type(),", "invalid type for 'register'");
    reject(fixture, "registers = 256,", "registers = 0,", "'registers' must be positive");
    reject(fixture, "registers = 256,", "registers = -1,", "'registers' must be positive");
    reject(fixture, "registers = 256,", "registers = 256.0,", "invalid type for 'registers'");
    reject(fixture, "memory = \"MainMemory\",", "extra = 'x',", "unknown field 'extra'");
    reject(fixture, "memory = \"MainMemory\",", "", "missing required field 'memory'");
    reject(fixture, "memory = \"MainMemory\",", "memory = 'a', ['memory'] = 'b',", "duplicate field 'memory'");
    reject(fixture, "memory = \"MainMemory\",", "[calculate()] = 'memory',", "'state' requires literal named fields");
    reject(fixture, "memory = \"MainMemory\",", "memory = false,", "invalid type for 'memory'");
    reject(fixture, R"lua("load", "store")lua", "'load', 'load'", "duplicate 'operations' entry 'load'");
    reject(fixture, R"lua("load", "store")lua", "'load', store = 'store'", "'operations' requires an array");
    reject(fixture, "operations = {", "-- operations = {", "missing required field 'operations'");
    reject(fixture, "register_state = \"SSA\",", "extra = 'x',", "unknown field 'extra'");
    reject(fixture, "register_state = \"SSA\",", "", "missing required field 'register_state'");
    reject(fixture, "register_state = \"SSA\",", "register_state = '',", "'register_state' must be nonempty text");
    reject(fixture, "memory_state = \"MemorySSA\",", "memory_state = Reg,", "invalid type for 'memory_state'");
    reject(fixture, "\"implicit_operands\"", "'register_aliases'", "duplicate 'normalise' entry 'register_aliases'");
    reject(fixture, "\"stack_accesses\"", "'direct_branch_targets'", "duplicate 'recover' entry 'direct_branch_targets'");
    reject(fixture, "\"stack_accesses\"", R"lua('stack\000accesses')lua", "without NUL");
}

} // namespace

int main(int argc, char **argv) {
    try {
        check(argc == 2, "expected path to 04-register-vm-lifting");
        run(argv[1]);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
