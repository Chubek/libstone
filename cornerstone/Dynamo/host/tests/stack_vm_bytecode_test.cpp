#include <dynamo/ldynamo.hpp>
#include <dynamo/stack_vm_bytecode.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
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
    for (unsigned i = 0; i < width; ++i)
        bytes.at(offset + i) = static_cast<std::uint8_t>((value >> (8 * i)) & 255);
}

// Test-only encoder independent of the decoder, following the documented layout.
Bytes encode(const StackVmProgram &program) {
    const std::map<std::string, unsigned> opcodes{
        {"iconst", 1}, {"iadd", 2}, {"isub", 3}, {"idup", 4}, {"iswap", 5},
        {"ipop", 6}, {"ijump", 7}, {"ibranchz", 8}, {"ibranchnz", 9}, {"ireturn", 10}};
    Bytes bytes(16 + program.instructions.size() * 12, 0);
    bytes[0] = 'D'; bytes[1] = 'S'; bytes[2] = 'V'; bytes[3] = 'M';
    put(bytes, 4, 1, 2); put(bytes, 6, 16, 2);
    put(bytes, 8, program.instructions.size(), 4); put(bytes, 12, 12, 2);
    for (std::size_t i = 0; i < program.instructions.size(); ++i) {
        const auto &inst = program.instructions[i];
        const auto base = 16 + i * 12;
        bytes[base] = static_cast<std::uint8_t>(opcodes.at(inst.op));
        put(bytes, base + 2, inst.targets.size() > 0 ? inst.targets[0] : 0xffff, 2);
        put(bytes, base + 4, inst.targets.size() > 1 ? inst.targets[1] : 0xffff, 2);
        put(bytes, base + 6, 0, 2);
        const auto immediate = static_cast<std::uint32_t>(inst.immediate.value_or(0));
        put(bytes, base + 8, immediate, 4);
    }
    return bytes;
}

void rejected(const Model &model, const Bytes &bytes, std::string_view message) {
    try { decode_stack_vm_bytecode(model, bytes); }
    catch (const std::invalid_argument &error) {
        check(std::string_view(error.what()).find(message) != std::string_view::npos,
              "unexpected format diagnostic");
        return;
    }
    throw std::runtime_error("malformed or unsupported bytes were accepted: " + std::string(message));
}

void run(const std::filesystem::path &example) {
    const auto control = read(example / "facets/ir.stackvm.lua");
    const auto model_with = [](const std::string &text) {
        return build({"stackvm", "stack_vm", {"bytecode-profile.lua", text}, {}});
    };
    const auto vm = model_with(control);
    const auto linear = build({"stackvm", "linear", {"linear.lua",
        "return {name='stackvm', kind='linear', operations = { {name='ret', operands={}} } }"}, {}});
    const auto fixture = [&](const char *name) {
        return parse_stack_vm_program(read(example / "contracts" / name));
    };
    for (const auto *name : {"stack-program.json", "stack-program.branch.json",
                            "stack-program.loop.json", "stack-program.infinite.json"}) {
        const auto source = fixture(name);
        const auto decoded = decode_stack_vm_bytecode(vm, encode(source));
        check(decoded.ir == source.ir && decoded.instructions.size() == source.instructions.size(),
              "decoded shape differs from JSON");
        for (std::size_t i = 0; i < source.instructions.size(); ++i) {
            const auto &a = source.instructions[i];
            const auto &b = decoded.instructions[i];
            check(a.op == b.op && a.immediate == b.immediate && a.targets == b.targets &&
                  !b.cell && !b.callee, "decoded instruction differs from JSON");
        }
        const auto before = check_stack_vm_program(vm, source, 32);
        const auto after = check_stack_vm_program(vm, decoded, 32);
        check(before.status == after.status && before.value == after.value && before.steps == after.steps &&
              before.diagnostics.size() == after.diagnostics.size(), "bytes changed VM behavior");
    }

    const auto bytes = encode(fixture("stack-program.json"));
    for (std::size_t length = 0; length < bytes.size(); ++length)
        rejected(vm, Bytes(bytes.begin(), bytes.begin() + length), "stack bytecode");
    auto extra = bytes; extra.push_back(0); rejected(vm, extra, "exact file length");
    for (const auto &[offset, value, width, error] :
         std::vector<std::tuple<std::size_t, std::uint64_t, unsigned, const char *>>{
             {0, 0, 1, "magic"}, {4, 2, 2, "unsupported version"}, {6, 17, 2, "header size"},
             {12, 24, 2, "record size"}, {14, 1, 2, "reserved"}, {8, 0, 4, "instruction count"},
             {8, 4097, 4, "instruction count"}, {8, 0xffffffff, 4, "instruction count"},
             {16, 0, 1, "opcode"}, {16, 11, 1, "opcode"}, {16, 255, 1, "opcode"},
             {17, 1, 1, "reserved record"}, {16 + 6, 1, 2, "reserved record"},
             {18, 0, 2, "unused target"}, {20, 0, 2, "unused target"},
             {16 + 2 * 12 + 8, 1, 4, "unused immediate"},
             {16 + 3 * 12 + 8, 1, 4, "unused immediate"},
             {16 + 3 * 12 + 2, 1, 2, "unused target"}}) {
        auto bad = bytes; put(bad, offset, value, width); rejected(vm, bad, error);
    }
    // A target outside the instruction count is rejected in every record,
    // including one that can never be reached.
    auto jump = decode_stack_vm_bytecode(vm, bytes);
    jump.instructions.insert(jump.instructions.begin(), {"ijump", {}, {4}, {}, {}});
    auto jump_bytes = encode(jump);
    put(jump_bytes, 18, 5, 2);
    rejected(vm, jump_bytes, "target outside");
    // Noncanonical reserved bytes are rejected on each opcode.
    for (unsigned opcode = 1; opcode <= 10; ++opcode) {
        StackVmProgram one{"stackvm", {}};
        one.instructions.push_back({"ijump", {}, {0}, {}, {}});
        auto all = encode(one);
        all[16] = static_cast<std::uint8_t>(opcode);
        put(all, 17, 1, 1);
        rejected(vm, all, "reserved record");
    }
    for (const auto value : {std::numeric_limits<std::int32_t>::min(), std::int32_t{-1},
                            std::int32_t{0}, std::numeric_limits<std::int32_t>::max()}) {
        StackVmProgram source{"stackvm", {{"iconst", value, {}, {}, {}}, {"ireturn", {}, {}, {}, {}}}};
        const auto decoded = decode_stack_vm_bytecode(vm, encode(source));
        check(decoded.instructions[0].immediate == value, "signed i32 bits changed");
        check(check_stack_vm_program(vm, decoded, 2).value == value, "signed i32 return changed");
    }
    StackVmProgram largest{"stackvm", {}};
    largest.instructions.resize(4096, {"iconst", 1, {}, {}, {}});
    auto limit = encode(largest);
    check(limit.size() == max_stack_vm_bytecode_bytes &&
          decode_stack_vm_bytecode(vm, limit).instructions.size() == 4096, "maximum bytecode rejected");
    limit.push_back(0); rejected(vm, limit, "exceeds");

    const auto replace = [&](std::string_view from, std::string_view to) {
        auto text = control;
        const auto at = text.find(from);
        check(at != std::string::npos, "missing profile replacement anchor");
        text.replace(at, from.size(), to);
        return model_with(text);
    };
    const auto alias = replace("name = \"isub\"", "name = 'difference'");
    const auto aliased = decode_stack_vm_bytecode(alias, bytes);
    check(aliased.instructions[2].op == "difference" &&
          check_stack_vm_program(alias, aliased, 4).value == 42,
          "decoder guessed the operation name rather than using semantics");
    rejected(replace("semantics = \"i32.sub.checked\"", "semantics = 'i32.native'"), bytes,
             "missing semantic");
    rejected(replace("semantics = \"i32.sub.checked\"", "semantics = 'i32.const'"), bytes,
             "ambiguous semantic");
    rejected(linear, bytes, "stack_vm model");
}

} // namespace

int main(int argc, char **argv) {
    try {
        check(argc == 2, "expected stack example path");
        run(argv[1]);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
