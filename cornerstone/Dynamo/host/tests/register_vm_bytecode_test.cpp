#include <dynamo/ldynamo.hpp>
#include <dynamo/register_vm_bytecode.hpp>
#include <dynamo/register_vm_lift.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <stdexcept>
#include <tuple>

namespace {
using namespace dynamo;
using Bytes = std::vector<std::uint8_t>;

void check(bool value, const char *message) {
    if (!value) throw std::runtime_error(message);
}

std::string read(const std::filesystem::path &path) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("cannot read fixture " + path.string());
    return {std::istreambuf_iterator<char>(input), {}};
}

void put(Bytes &bytes, std::size_t offset, std::uint64_t value, unsigned width) {
    for (unsigned i = 0; i < width; ++i) bytes.at(offset + i) = (value >> (8 * i)) & 255;
}

// Test-only encoder independent of the decoder, following the documented layout.
Bytes encode(const RegisterVmProgram &program) {
    const std::map<std::string, unsigned> opcodes{
        {"const", 1}, {"add", 2}, {"sub", 3}, {"eq", 4}, {"jump", 5}, {"branch", 6}, {"ret", 7}};
    Bytes bytes(16 + program.instructions.size() * 24, 0);
    bytes[0] = 'D'; bytes[1] = 'R'; bytes[2] = 'V'; bytes[3] = 'M';
    put(bytes, 4, 1, 2); put(bytes, 6, 16, 2);
    put(bytes, 8, program.instructions.size(), 4); put(bytes, 12, 24, 2);
    for (std::size_t i = 0; i < program.instructions.size(); ++i) {
        const auto &inst = program.instructions[i];
        const auto base = 16 + i * 24;
        bytes[base] = opcodes.at(inst.op);
        put(bytes, base + 2, inst.destination.value_or(0xffff), 2);
        for (std::size_t j = 0; j < 2; ++j) {
            put(bytes, base + 4 + 2 * j, j < inst.arguments.size() ? inst.arguments[j] : 0xffff, 2);
            put(bytes, base + 8 + 4 * j, j < inst.targets.size() ? inst.targets[j] : 0xffffffff, 4);
        }
        put(bytes, base + 16, static_cast<std::uint64_t>(inst.immediate.value_or(0)), 8);
    }
    return bytes;
}

void rejected(const Model &model, const Bytes &bytes, std::string_view message) {
    try { decode_register_vm_bytecode(model, bytes); }
    catch (const std::invalid_argument &error) {
        check(std::string_view(error.what()).find(message) != std::string_view::npos,
              "unexpected format diagnostic");
        return;
    }
    throw std::runtime_error("malformed or unsupported bytes were accepted");
}

void run(const std::filesystem::path &example) {
    const auto control = read(example / "facets/ir.regvm.lua");
    const auto model_with = [](const std::string &text) {
        return build({"regvm", "register_vm", {"bytecode-profile.lua", text}, {}});
    };
    const auto vm = model_with(control);
    const auto ssa = build({"regvm", "graphical", {"ssa.lua", "return {name='regvm', kind='graphical'}"}, {}});
    const auto fixture = [&](const char *name) {
        return parse_register_vm_program(read(example / "contracts" / name));
    };
    for (const auto *name : {"register-program.json", "register-program.join-order.json",
                            "register-program.multiple-returns.json", "register-program.boolean-phi.json",
                            "register-program.dead-kinds.json", "register-program.loop.json",
                            "register-program.overflow.json", "register-program.invalid-assignment.json"}) {
        const auto source = fixture(name);
        const auto bytes = encode(source);
        const auto decoded = decode_register_vm_bytecode(vm, bytes);
        check(decoded.ir == source.ir && decoded.instructions.size() == source.instructions.size(), "decoded shape");
        for (std::size_t i = 0; i < source.instructions.size(); ++i) {
            const auto &a = source.instructions[i]; const auto &b = decoded.instructions[i];
            check(a.op == b.op && a.destination == b.destination && a.arguments == b.arguments &&
                  a.targets == b.targets && a.immediate == b.immediate, "decoded instruction differs from JSON");
        }
        const auto before = check_register_vm_program(vm, source, 32);
        const auto after = check_register_vm_program(vm, decoded, 32);
        check(before.status == after.status && before.value == after.value && before.steps == after.steps,
              "bytes changed VM behavior");
        const auto lifted = lift_register_vm_program(vm, decoded, ssa);
        const auto original = lift_register_vm_program(vm, source, ssa);
        check(lifted.status == original.status && lifted.checked_return == original.checked_return,
              "bytes changed lift behavior");
    }

    const auto bytes = encode(fixture("register-program.json"));
    for (std::size_t length = 0; length < bytes.size(); ++length)
        rejected(vm, Bytes(bytes.begin(), bytes.begin() + length), "register bytecode");
    auto extra = bytes; extra.push_back(0); rejected(vm, extra, "exact file length");
    for (const auto &[offset, value, width, error] : std::vector<std::tuple<std::size_t, std::uint64_t, unsigned, const char *>>{
        std::tuple<std::size_t, std::uint64_t, unsigned, const char *>{0, 0, 1, "magic"},
        {4, 2, 2, "unsupported version"}, {6, 17, 2, "header size"}, {12, 23, 2, "record size"},
        {14, 1, 2, "reserved"}, {8, 0, 4, "instruction count"}, {8, 4097, 4, "instruction count"},
        {8, 0xffffffff, 4, "instruction count"}, {16, 0, 1, "opcode"}, {16, 8, 1, "opcode"},
        {16, 255, 1, "opcode"}, {17, 1, 1, "reserved"}, {18, 256, 2, "register outside"},
        {18, 0xffff, 2, "register outside"}, {20, 0, 2, "unused register"},
        {24, 0, 4, "unused target"}, {16 + 3 * 24 + 8, 8, 4, "target outside"},
        {16 + 3 * 24 + 12, 0xffffffff, 4, "target outside"},
        {16 + 3 * 24 + 4, 256, 2, "register outside"},
        {16 + 3 * 24 + 6, 0, 2, "unused register"},
        {16 + 5 * 24 + 2, 0, 2, "unused register"},
        {16 + 5 * 24 + 12, 0, 4, "unused target"},
        {16 + 7 * 24 + 16, 1, 8, "unused immediate"}}) {
        auto bad = bytes; put(bad, offset, value, width); rejected(vm, bad, error);
    }
    // Noncanonical fields are rejected on each opcode, including dead records.
    for (unsigned opcode = 1; opcode <= 7; ++opcode) {
        auto source = fixture("register-program.json");
        auto all = encode(source);
        std::size_t base = 0;
        for (std::size_t i = 0; i < source.instructions.size(); ++i)
            if (all[16 + i * 24] == opcode) base = 16 + i * 24;
        check(base != 0, "fixture does not cover every opcode");
        put(all, base + 1, 1, 1); rejected(vm, all, "reserved record");
    }
    auto dead = fixture("register-program.json");
    dead.instructions.insert(dead.instructions.begin(), {"jump", {}, {}, {}, {8}});
    auto dead_bytes = encode(dead);
    dead_bytes[16 + 24] = 255;
    rejected(vm, dead_bytes, "opcode");

    for (const auto value : {std::numeric_limits<std::int64_t>::min(), std::int64_t{-1},
                            std::int64_t{0}, std::numeric_limits<std::int64_t>::max()}) {
        RegisterVmProgram source{"regvm", {{"const", 0, {}, value, {}}, {"ret", {}, {0}, {}, {}}}};
        const auto decoded = decode_register_vm_bytecode(vm, encode(source));
        check(decoded.instructions[0].immediate == value, "signed i64 bits changed");
        check(check_register_vm_program(vm, decoded, 2).value == value, "signed i64 return changed");
    }
    RegisterVmProgram largest{"regvm", {}};
    largest.instructions.resize(4096, {"const", 0, {}, 0, {}});
    auto limit = encode(largest);
    check(limit.size() == max_register_vm_bytecode_bytes &&
          decode_register_vm_bytecode(vm, limit).instructions.size() == 4096, "maximum bytecode rejected");
    limit.push_back(0); rejected(vm, limit, "exceeds");

    const auto replace = [&](std::string_view from, std::string_view to) {
        auto text = control;
        const auto at = text.find(from);
        check(at != std::string::npos, "missing profile replacement anchor");
        text.replace(at, from.size(), to);
        return model_with(text);
    };
    const auto alias = replace("const = \"i64.const\"", "load = \"i64.const\"");
    const auto aliased = decode_register_vm_bytecode(alias, bytes);
    check(aliased.instructions[0].op == "load" && check_register_vm_program(alias, aliased, 8).value == 42,
          "decoder guessed the operation name rather than using semantics");
    rejected(replace("const = \"i64.const\",", ""), bytes, "missing semantic");
    rejected(replace("const = \"i64.const\",", "const = \"i64.const\", load = \"i64.const\","), bytes, "ambiguous semantic");
    rejected(replace("registers = 256", "registers = 1025"), bytes, "1 through 1024");
    rejected(ssa, bytes, "register_vm model");
    // The highest permitted register index is representable without a sentinel collision.
    auto wide = replace("registers = 256", "registers = 1024");
    RegisterVmProgram edge{"regvm", {{"const", 1023, {}, 7, {}}, {"ret", {}, {1023}, {}, {}}}};
    check(check_register_vm_program(wide, decode_register_vm_bytecode(wide, encode(edge)), 2).value == 7,
          "register 1023 must work");
}
} // namespace

int main(int argc, char **argv) {
    try {
        check(argc == 2, "expected register example path");
        run(argv[1]);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
