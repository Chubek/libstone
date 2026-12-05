// Input hardening: every raw-input entry point is exercised against one shared
// malformed corpus, and the well-formed controls must still parse, verify and
// round-trip exactly.
//
//   dynamo-input-hardening-test [CORPUS_DIR]
//
// CORPUS_DIR defaults to the directory baked in by CMake (or $DYNAMO_INPUT_CORPUS_DIR).
// Prints PASS=<n> and returns non-zero on the first summary failure.
#include <dynamo/ldynamo.hpp>
#include <dynamo/register_vm.hpp>
#include <dynamo/register_vm_bytecode.hpp>
#include <dynamo/ssa.hpp>
#include <dynamo/stack_vm.hpp>
#include <dynamo/stack_vm_bytecode.hpp>
#include <dynamo/vm_program.hpp>

#include "../src/ssa_json.hpp" // detail::encode_ssa_program: canonical SSA serializer.

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef DYNAMO_INPUT_CORPUS_DIR
#define DYNAMO_INPUT_CORPUS_DIR ""
#endif

namespace {

namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;

int passed = 0;
int failed = 0;

void expect(bool ok, const std::string &label) {
    if (ok) {
        ++passed;
        return;
    }
    ++failed;
    std::cerr << "FAIL: " << label << '\n';
}

Bytes slurp(const fs::path &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("cannot read " + path.string());
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

// ---------------------------------------------------------------- the models
// A register-VM and a stack-VM declaration, inline so this test needs nothing
// but the corpus directory. Both mirror examples 04 and 03.

const char *register_profile = R"lua(
{!dynamo_ir#register_vm:(regvm)}
local typing = require("typing")
local Reg = typing.NewTerm("RegVM.Reg", function(v)
    return type(v) == "string" and v:match("^v[0-9]+$") ~= nil
end)
local ir = {
    name = "regvm",
    kind = "register_vm",
    register = Reg,
    registers = 256,
    state = {
        registers = "array<256, Word>",
        memory = "MainMemory",
        pc = "addr<64, MainMemory>",
    },
    operations = { "load", "store", "add", "sub", "branch", "call", "ret", "const", "eq", "jump" },
    semantics = {
        const = "i64.const",
        add = "i64.add.checked",
        sub = "i64.sub.checked",
        eq = "eq",
        jump = "jump",
        branch = "branch",
        ret = "i64.return",
    },
    lifting = {
        register_state = "SSA",
        memory_state = "MemorySSA",
        normalise = { "register_aliases", "implicit_operands", "addressing_modes" },
        recover = { "direct_branch_targets", "call_return_patterns", "stack_accesses" },
    },
}
return ir
)lua";

const char *stack_profile = R"lua(
{!dynamo_ir#stack_vm:(stackvm)}
local typing = require("typing")
local Value = typing.NewTerm("StackVM.Value", function(v)
    return type(v) == "table" and v.width == 32
end)
local ir = {
    name = "stackvm",
    kind = "stack_vm",
    state = {
        operand_stack = "Stack<Value>",
        call_stack = "Stack<Frame>",
        ip = "uint<32>",
        memory = "Heap",
    },
    value = Value,
    instructions = {
        { name = "iconst", encoding = { 0x11, "leb128" }, effect = { pop = 0, push = 1 },
          semantics = "i32.const" },
        { name = "iadd",   encoding = { 0x10 },          effect = { pop = 2, push = 1 },
          semantics = "i32.add.checked" },
        { name = "isub",   encoding = { 0x12 },          effect = { pop = 2, push = 1 },
          semantics = "i32.sub.checked" },
        { name = "idup", encoding = { 0x14 }, effect = { pop = 1, push = 2 },
          semantics = "i32.dup" },
        { name = "iswap", encoding = { 0x15 }, effect = { pop = 2, push = 2 },
          semantics = "i32.swap" },
        { name = "ipop", encoding = { 0x16 }, effect = { pop = 1, push = 0 },
          semantics = "i32.pop" },
        { name = "ijump", encoding = { 0x17, "target" }, effect = { pop = 0, push = 0 },
          semantics = "i32.jump" },
        { name = "ibranchz", encoding = { 0x18, "target", "target" }, effect = { pop = 1, push = 0 },
          semantics = "i32.branchz" },
        { name = "ibranchnz", encoding = { 0x19, "target", "target" }, effect = { pop = 1, push = 0 },
          semantics = "i32.branchnz" },
        { name = "ireturn", encoding = { 0x13 },         effect = { pop = 1, push = 0 },
          semantics = "i32.return" },
    },
    verification = "stack_depth_consistency",
}
return ir
)lua";

const dynamo::Model &register_model() {
    static const dynamo::Model model =
        dynamo::build({"regvm", "register_vm", {"ir.regvm.lua", register_profile}, {}});
    return model;
}

const dynamo::Model &stack_model() {
    static const dynamo::Model model =
        dynamo::build({"stackvm", "stack_vm", {"ir.stackvm.lua", stack_profile}, {}});
    return model;
}

// --------------------------------------------------------------- the outcome
// Returns the stable rejection code, "check:<code>" for a program that parses
// but is refused by the public VM checker, or "" when the input was accepted.
std::string outcome(std::string_view format, const Bytes &bytes) {
    const std::string text(bytes.begin(), bytes.end());
    try {
        if (format == "ssa") {
            (void)dynamo::parse_ssa_program(text);
            return {};
        }
        if (format == "regvm") {
            const auto program = dynamo::parse_register_vm_program(text);
            const auto result = dynamo::check_register_vm_program(register_model(), program);
            if (result.status == dynamo::VmProgramStatus::invalid && !result.diagnostics.empty())
                return "check:" + result.diagnostics.front().code;
            return {};
        }
        if (format == "stackvm") {
            const auto program = dynamo::parse_stack_vm_program(text);
            const auto result = dynamo::check_stack_vm_program(stack_model(), program);
            if (result.status == dynamo::VmProgramStatus::invalid && !result.diagnostics.empty())
                return "check:" + result.diagnostics.front().code;
            return {};
        }
        if (format == "drvm") {
            (void)dynamo::decode_register_vm_bytecode(register_model(), bytes);
            return {};
        }
        if (format == "dsvm") {
            (void)dynamo::decode_stack_vm_bytecode(stack_model(), bytes);
            return {};
        }
    } catch (const dynamo::InputRejected &error) {
        return error.code();
    } catch (const std::invalid_argument &error) {
        return "untyped:" + std::string(error.what());
    }
    return "unknown-format";
}

// The corpus class names are the expected codes, with the documented
// exceptions: bytecode count bounds and the model-bound operation names.
std::string expected_code(std::string_view format, std::string_view klass) {
    if (klass == "unknown-op" && (format == "regvm" || format == "stackvm"))
        return "check:vm.opcode";
    if (klass == "bad-count") return "out-of-range";
    if (klass == "nul-byte") return "malformed-json";
    return std::string(klass);
}

bool is_json_format(std::string_view format) {
    return format == "ssa" || format == "regvm" || format == "stackvm";
}

// ------------------------------------------------------------- the round trip
bool same(const dynamo::SsaProgram &a, const dynamo::SsaProgram &b) {
    if (a.ir != b.ir || a.entry != b.entry || a.parameters.size() != b.parameters.size() ||
        a.blocks.size() != b.blocks.size())
        return false;
    for (std::size_t i = 0; i < a.parameters.size(); ++i)
        if (a.parameters[i].id != b.parameters[i].id || a.parameters[i].type != b.parameters[i].type)
            return false;
    for (std::size_t i = 0; i < a.blocks.size(); ++i) {
        if (a.blocks[i].id != b.blocks[i].id ||
            a.blocks[i].instructions.size() != b.blocks[i].instructions.size())
            return false;
        for (std::size_t j = 0; j < a.blocks[i].instructions.size(); ++j) {
            const auto &x = a.blocks[i].instructions[j];
            const auto &y = b.blocks[i].instructions[j];
            if (x.op != y.op || x.result != y.result || x.type != y.type || x.args.size() != y.args.size() ||
                x.targets != y.targets || x.incoming.size() != y.incoming.size())
                return false;
            for (std::size_t k = 0; k < x.args.size(); ++k)
                if (x.args[k].value != y.args[k].value || x.args[k].type != y.args[k].type)
                    return false;
            for (std::size_t k = 0; k < x.incoming.size(); ++k)
                if (x.incoming[k].block != y.incoming[k].block ||
                    x.incoming[k].value.value != y.incoming[k].value.value ||
                    x.incoming[k].value.type != y.incoming[k].value.type)
                    return false;
        }
    }
    return true;
}

bool same(const std::vector<dynamo::RegisterVmOperation> &a,
          const std::vector<dynamo::RegisterVmOperation> &b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i].op != b[i].op || a[i].destination != b[i].destination ||
            a[i].arguments != b[i].arguments || a[i].immediate != b[i].immediate ||
            a[i].targets != b[i].targets || a[i].cell != b[i].cell || a[i].callee != b[i].callee)
            return false;
    return true;
}

bool same(const dynamo::RegisterVmProgram &a, const dynamo::RegisterVmProgram &b) {
    if (a.ir != b.ir || a.memory != b.memory || a.call_depth != b.call_depth ||
        a.functions.size() != b.functions.size() || !same(a.instructions, b.instructions))
        return false;
    for (std::size_t i = 0; i < a.functions.size(); ++i)
        if (a.functions[i].name != b.functions[i].name ||
            !same(a.functions[i].instructions, b.functions[i].instructions))
            return false;
    return true;
}

bool same(const dynamo::StackVmProgram &a, const dynamo::StackVmProgram &b) {
    if (a.ir != b.ir || a.memory != b.memory || a.call_depth != b.call_depth ||
        a.functions.size() != b.functions.size() || a.instructions.size() != b.instructions.size())
        return false;
    for (std::size_t i = 0; i < a.instructions.size(); ++i) {
        const auto &x = a.instructions[i];
        const auto &y = b.instructions[i];
        if (x.op != y.op || x.immediate != y.immediate || x.targets != y.targets ||
            x.cell != y.cell || x.callee != y.callee)
            return false;
    }
    for (std::size_t i = 0; i < a.functions.size(); ++i)
        if (a.functions[i].name != b.functions[i].name)
            return false;
    return true;
}

// Canonical test-local serializers for the VM programs: this library has no
// public emitter for them, and the round trip is what the hardening must keep.
std::string serialize(const dynamo::RegisterVmProgram &program) {
    auto instruction = [](const dynamo::RegisterVmOperation &operation) {
        Json::Value out(Json::objectValue);
        out["op"] = operation.op;
        if (operation.destination) out["dst"] = Json::UInt64(*operation.destination);
        if (!operation.arguments.empty()) {
            out["args"] = Json::Value(Json::arrayValue);
            for (const auto argument : operation.arguments)
                out["args"].append(Json::UInt64(argument));
        }
        if (!operation.targets.empty()) {
            out["targets"] = Json::Value(Json::arrayValue);
            for (const auto target : operation.targets)
                out["targets"].append(Json::UInt64(target));
        }
        if (operation.immediate) out["imm"] = Json::Int64(*operation.immediate);
        if (operation.cell) out["cell"] = Json::UInt64(*operation.cell);
        if (operation.callee) out["callee"] = *operation.callee;
        return out;
    };
    Json::Value root(Json::objectValue);
    root["protocol"] = "dynamo.register-program.v1";
    root["ir"] = program.ir;
    root["instructions"] = Json::Value(Json::arrayValue);
    for (const auto &operation : program.instructions)
        root["instructions"].append(instruction(operation));
    if (!program.memory.empty()) {
        root["memory"] = Json::Value(Json::arrayValue);
        for (const auto value : program.memory) root["memory"].append(Json::Int64(value));
    }
    if (!program.functions.empty()) {
        root["functions"] = Json::Value(Json::arrayValue);
        for (const auto &function : program.functions) {
            Json::Value entry(Json::objectValue);
            entry["name"] = function.name;
            entry["instructions"] = Json::Value(Json::arrayValue);
            for (const auto &operation : function.instructions)
                entry["instructions"].append(instruction(operation));
            root["functions"].append(std::move(entry));
        }
    }
    root["call_depth"] = Json::UInt64(program.call_depth);
    Json::StreamWriterBuilder writer;
    writer["indentation"] = "";
    return Json::writeString(writer, root);
}

std::string serialize(const dynamo::StackVmProgram &program) {
    auto instruction = [](const dynamo::StackVmOperation &operation) {
        Json::Value out(Json::objectValue);
        out["op"] = operation.op;
        if (operation.immediate) out["imm"] = Json::Int64(*operation.immediate);
        if (!operation.targets.empty()) {
            out["targets"] = Json::Value(Json::arrayValue);
            for (const auto target : operation.targets)
                out["targets"].append(Json::UInt64(target));
        }
        if (operation.cell) out["cell"] = Json::UInt64(*operation.cell);
        if (operation.callee) out["callee"] = *operation.callee;
        return out;
    };
    Json::Value root(Json::objectValue);
    root["protocol"] = "dynamo.stack-program.v1";
    root["ir"] = program.ir;
    root["instructions"] = Json::Value(Json::arrayValue);
    for (const auto &operation : program.instructions)
        root["instructions"].append(instruction(operation));
    if (!program.memory.empty()) {
        root["memory"] = Json::Value(Json::arrayValue);
        for (const auto value : program.memory) root["memory"].append(Json::Int64(value));
    }
    if (!program.functions.empty()) {
        root["functions"] = Json::Value(Json::arrayValue);
        for (const auto &function : program.functions) {
            Json::Value entry(Json::objectValue);
            entry["name"] = function.name;
            entry["instructions"] = Json::Value(Json::arrayValue);
            for (const auto &operation : function.instructions)
                entry["instructions"].append(instruction(operation));
            root["functions"].append(std::move(entry));
        }
    }
    root["call_depth"] = Json::UInt64(program.call_depth);
    Json::StreamWriterBuilder writer;
    writer["indentation"] = "";
    return Json::writeString(writer, root);
}

void put(Bytes &bytes, std::size_t offset, std::uint64_t value, unsigned width) {
    for (unsigned i = 0; i < width; ++i) bytes.at(offset + i) = (value >> (8 * i)) & 255;
}

// Test-only encoders following docs/13 and docs/14, independent of the decoders.
Bytes encode(const dynamo::RegisterVmProgram &program) {
    const std::map<std::string, unsigned> opcodes{
        {"const", 1}, {"add", 2}, {"sub", 3}, {"eq", 4}, {"jump", 5}, {"branch", 6}, {"ret", 7}};
    Bytes bytes(16 + program.instructions.size() * 24, 0);
    bytes[0] = 'D'; bytes[1] = 'R'; bytes[2] = 'V'; bytes[3] = 'M';
    put(bytes, 4, 1, 2); put(bytes, 6, 16, 2);
    put(bytes, 8, program.instructions.size(), 4); put(bytes, 12, 24, 2);
    for (std::size_t i = 0; i < program.instructions.size(); ++i) {
        const auto &inst = program.instructions[i];
        const auto base = 16 + i * 24;
        bytes[base] = static_cast<std::uint8_t>(opcodes.at(inst.op));
        put(bytes, base + 2, inst.destination.value_or(0xffff), 2);
        for (std::size_t j = 0; j < 2; ++j) {
            put(bytes, base + 4 + 2 * j, j < inst.arguments.size() ? inst.arguments[j] : 0xffff, 2);
            put(bytes, base + 8 + 4 * j, j < inst.targets.size() ? inst.targets[j] : 0xffffffff, 4);
        }
        put(bytes, base + 16, static_cast<std::uint64_t>(inst.immediate.value_or(0)), 8);
    }
    return bytes;
}

Bytes encode(const dynamo::StackVmProgram &program) {
    const std::map<std::string, unsigned> opcodes{
        {"iconst", 1}, {"iadd", 2}, {"isub", 3}, {"idup", 4}, {"iswap", 5}, {"ipop", 6},
        {"ijump", 7}, {"ibranchz", 8}, {"ibranchnz", 9}, {"ireturn", 10}};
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
        put(bytes, base + 8, static_cast<std::uint32_t>(inst.immediate.value_or(0)), 4);
    }
    return bytes;
}

// -------------------------------------------------------------- the test body
std::string text_of(const Bytes &bytes) { return {bytes.begin(), bytes.end()}; }

void round_trips(const fs::path &corpus) {
    {
        const auto source = dynamo::parse_ssa_program(text_of(slurp(corpus / "ssa-control.json")));
        Json::StreamWriterBuilder writer;
        writer["indentation"] = "";
        const auto text = Json::writeString(writer, dynamo::detail::encode_ssa_program(source));
        const auto again = dynamo::parse_ssa_program(text);
        expect(same(source, again), "ssa control round trip is exact");
        expect(text.find("\"protocol\":\"dynamo.ssa-program.v1\"") != std::string::npos,
               "ssa canonical form names the protocol once");
    }
    {
        const auto source = dynamo::parse_register_vm_program(text_of(slurp(corpus / "regvm-control.json")));
        const auto again = dynamo::parse_register_vm_program(serialize(source));
        expect(same(source, again), "register program round trip is exact");
    }
    {
        const auto source = dynamo::parse_stack_vm_program(text_of(slurp(corpus / "stackvm-control.json")));
        const auto again = dynamo::parse_stack_vm_program(serialize(source));
        expect(same(source, again), "stack program round trip is exact");
    }
    {
        const auto bytes = slurp(corpus / "drvm-control.drvm");
        const auto decoded = dynamo::decode_register_vm_bytecode(register_model(), bytes);
        const auto again = dynamo::decode_register_vm_bytecode(register_model(), encode(decoded));
        expect(same(decoded, again), "register bytecode round trip is exact");
        expect(encode(decoded) == bytes, "register bytecode re-encodes byte for byte");
    }
    {
        const auto bytes = slurp(corpus / "dsvm-control.dsvm");
        const auto decoded = dynamo::decode_stack_vm_bytecode(stack_model(), bytes);
        const auto again = dynamo::decode_stack_vm_bytecode(stack_model(), encode(decoded));
        expect(same(decoded, again), "stack bytecode round trip is exact");
        expect(encode(decoded) == bytes, "stack bytecode re-encodes byte for byte");
    }
}

// Bounds that are asserted on generated input rather than committed fixtures:
// a 1 MiB document and an over-long program would bloat the corpus.
void synthetic_bounds(const fs::path &corpus) {
    for (const auto &[format, control] : std::vector<std::pair<std::string, std::string>>{
             {"ssa", "ssa-control.json"}, {"regvm", "regvm-control.json"},
             {"stackvm", "stackvm-control.json"}}) {
        const auto text = text_of(slurp(corpus / control));
        // Leading whitespace is legal JSON, so this is a well-formed document
        // that only the byte bound can refuse.
        const std::string oversize((1u << 20) + 1, ' ');
        const auto code = outcome(format, Bytes(oversize.begin(), oversize.end()));
        expect(code == "too-large", format + " 1 MiB + 1 document → " + code);
        const auto padded = oversize + text;
        expect(outcome(format, Bytes(padded.begin(), padded.end())) == "too-large",
               format + " padded document → too-large");

        // A document with the maximum byte size but too many containers.
        const std::string deep = std::string(200, '[') + std::string(200, ']');
        expect(outcome(format, Bytes(deep.begin(), deep.end())) == "too-deep",
               format + " deeply nested document → too-deep");
    }
    // The SSA node bound: 4100 one-instruction blocks are refused as too large.
    std::string many = R"({"protocol":"dynamo.ssa-program.v1","ir":"gssa","entry":"b0","parameters":[],"blocks":[)";
    for (int i = 0; i < 4100; ++i) {
        if (i) many += ',';
        many += R"({"id":"b)" + std::to_string(i) + R"(","instructions":[]})";
    }
    many += "]}";
    const auto code = outcome("ssa", Bytes(many.begin(), many.end()));
    expect(code == "too-large", "ssa 4100 blocks → " + code);

    // A bytecode file over the format's byte bound, before any field is read.
    const Bytes huge(100000, 0);
    expect(outcome("drvm", huge) == "too-large", "drvm 100000 zero bytes → too-large");
    expect(outcome("dsvm", huge) == "too-large", "dsvm 100000 zero bytes → too-large");
}

void run(const fs::path &corpus) {
    std::vector<fs::path> files;
    for (const auto &entry : fs::directory_iterator(corpus))
        if (entry.is_regular_file()) files.push_back(entry.path());
    std::ranges::sort(files);
    expect(!files.empty(), "corpus is nonempty");

    std::size_t controls = 0, rejected = 0;
    for (const auto &file : files) {
        const auto name = file.filename().string();
        const auto dash = name.find('-');
        const auto dot = name.find('.', dash == std::string::npos ? 0 : dash);
        if (dash == std::string::npos || dot == std::string::npos) {
            expect(false, name + ": expected <format>-<class>.<ext>");
            continue;
        }
        const auto format = name.substr(0, dash);
        const auto klass = name.substr(dash + 1, dot - dash - 1);
        const auto bytes = slurp(file);
        const auto code = outcome(format, bytes);
        if (klass == "control") {
            ++controls;
            expect(code.empty(), name + " is a control but was refused with " + code);
        } else {
            ++rejected;
            const auto wanted = expected_code(format, klass);
            expect(code == wanted, name + " → " + (code.empty() ? "accepted" : code) +
                                       " (wanted " + wanted + ")");
        }

        // Every document is also offered to the other entry points of its
        // family; each must refuse it rather than interpret it as its own.
        if (is_json_format(format)) {
            for (const std::string_view other : {"ssa", "regvm", "stackvm"}) {
                if (other == format) continue;
                const auto cross = outcome(other, bytes);
                expect(!cross.empty(), name + " accepted by " + std::string(other));
            }
        } else {
            const std::string_view other = format == "drvm" ? "dsvm" : "drvm";
            expect(!outcome(other, bytes).empty(), name + " accepted by " + std::string(other));
        }
    }

    std::cout << "corpus " << corpus << ": " << controls << " controls, " << rejected
              << " malformed documents\n";
    round_trips(corpus);
    synthetic_bounds(corpus);
}

} // namespace

int main(int argc, char **argv) {
    const std::string baked = DYNAMO_INPUT_CORPUS_DIR;
    const std::string corpus =
        argc > 1 ? argv[1]
                 : (!baked.empty() ? baked
                                   : (std::getenv("DYNAMO_INPUT_CORPUS_DIR")
                                          ? std::getenv("DYNAMO_INPUT_CORPUS_DIR")
                                          : "host/tests/input_hardening_corpus"));
    try {
        run(corpus);
    } catch (const std::exception &error) {
        std::cerr << "error: " << error.what() << '\n';
        ++failed;
    }
    std::cout << "PASS=" << passed << " FAIL=" << failed << '\n';
    return failed == 0 ? 0 : 1;
}
