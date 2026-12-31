#include "MLVM/backend/native.h"
#include "MLVM/backend/detail.hpp"

#include <cstdlib>
#include <iostream>

namespace {

using namespace mlvm::bekern::detail;

void check(bool condition, std::string_view message)
{
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

Value run(const char *name, const char *operation, const mlvm_k_value *payload = nullptr)
{
    auto options = object();
    put(options.get(), "operation", string(operation));
    return owned(mlvm_bekern_run(name, payload, options.get()));
}

Value result(const char *name, const char *operation, const mlvm_k_value *payload = nullptr)
{
    const auto envelope = run(name, operation, payload);
    const auto *out = get(envelope.get(), "result");
    check(text(get(out, "status")) == "ok", operation);
    return clone(get(out, "value"));
}

bool has_integer(const mlvm_k_value *value, long long expected)
{
    return value && value->kind == MLVM_K_INTEGER && value->as.integer == expected;
}

Value instruction(std::string_view opcode, std::string_view def, std::string_view use = {})
{
    auto value = object();
    auto defs = array();
    push(defs.get(), string(def));
    put(value.get(), "defs", std::move(defs));
    if (!use.empty()) {
        auto uses = array();
        push(uses.get(), string(use));
        put(value.get(), "uses", std::move(uses));
    }
    put(value.get(), "opcode", string(opcode));
    return value;
}

void test_machine_ir()
{
    auto payload = object();
    auto instructions = array();
    push(instructions.get(), instruction("const", "v0"));
    push(instructions.get(), instruction("add", "v1", "v0"));
    put(payload.get(), "instructions", std::move(instructions));
    auto patterns = object();
    auto pattern = object();
    put(pattern.get(), "opcode", string("ADD"));
    put(patterns.get(), "add", std::move(pattern));
    put(payload.get(), "patterns", std::move(patterns));

    auto intervals = result("domainlet.bekern.regalloc.live_interval", "compute_intervals", payload.get());
    const auto ranges = items(get(intervals.get(), "intervals"));
    check(ranges.size() == 2, "expected two live intervals");
    check(text(get(ranges[0], "name")) == "v0" && has_integer(get(ranges[0], "end"), 1),
          "producer must remain live through its use");

    auto schedule = result("bekern.schedule.list_scheduling", "schedule_dag", payload.get());
    const auto order = items(get(schedule.get(), "order"));
    check(order.size() == 2 && has_integer(order[0], 0) && has_integer(order[1], 1),
          "consumer was scheduled before its producer");

    auto selection = result("bekern.isel.instruction_selection", "select_instructions", payload.get());
    const auto selected = items(get(selection.get(), "instructions"));
    check(selected.size() == 2 && text(get(selected[1], "opcode")) == "ADD",
           "instruction selection did not use the requested pattern");
    check(text(items(get(selected[1], "defs")).front()) == "v1" &&
          text(items(get(selected[1], "uses")).front()) == "v0",
          "selection must preserve machine operands");
    check(text(get(items(get(payload.get(), "instructions"))[1], "opcode")) == "add",
          "BEKERN mutated caller data");
}

void test_selection_order_and_rules()
{
    auto payload = object();
    auto input = array();
    push(input.get(), instruction("add", "v0", "v1"));
    push(input.get(), instruction("ADD", "v0", "v1"));
    put(payload.get(), "instructions", std::move(input));
    auto patterns = object();
    put(patterns.get(), "add", string("ADD"));
    put(payload.get(), "patterns", std::move(patterns));
    auto selected = result("bekern.isel.instruction_selection", "select_instructions", payload.get());
    const auto output = items(get(selected.get(), "instructions"));
    check(has_integer(get(selected.get(), "matched"), 1) &&
          text(get(output[0], "opcode")) == "ADD" &&
          text(items(get(output[0], "uses")).front()) == "v1",
          "scalar rules must preserve operands and count per-instruction changes");

    auto universal = object();
    auto program = object();
    auto blocks = array();
    for (const auto *id : {"z", "a"}) {
        auto block = object();
        put(block.get(), "id", string(id));
        push(blocks.get(), std::move(block));
    }
    put(program.get(), "blocks", std::move(blocks));
    put(program.get(), "entry", string("z"));
    auto operations = array();
    for (const auto *id : {"first", "second", "third"}) {
        auto op = object();
        put(op.get(), "id", string(id));
        put(op.get(), "block", string(std::string_view(id) == "third" ? "a" : "z"));
        push(operations.get(), std::move(op));
    }
    put(program.get(), "operations", std::move(operations));
    put(universal.get(), "program", std::move(program));
    auto matches = array();
    for (const auto *id : {"third", "second", "first"}) {
        auto match = object();
        put(match.get(), "id", string(id));
        auto covers = array();
        push(covers.get(), string(id));
        put(match.get(), "covers", std::move(covers));
        push(matches.get(), std::move(match));
    }
    put(universal.get(), "matches", std::move(matches));
    auto result_value = result("bekern.isel.instruction_selection", "cover_dag", universal.get());
    const auto emitted = items(get(result_value.get(), "instructions"));
    check(emitted.size() == 3 && text(get(emitted[0], "match")) == "first" &&
          text(get(emitted[1], "match")) == "second" &&
          text(get(emitted[2], "match")) == "third",
          "machine instructions must follow block and operation order");
    put(get(universal.get(), "program"), "entry", string("missing"));
    auto invalid = run("bekern.isel.instruction_selection", "cover_dag", universal.get());
    check(text(get(get(invalid.get(), "result"), "status")) == "error",
          "unknown program entry must be rejected");
}

void test_target_operations()
{
    auto payload = object();
    auto words = array();
    push(words.get(), integer(0x11223344));
    put(payload.get(), "values", std::move(words));
    auto encoded = result("bekern.arch.riscv64_encoding", "encode_rv64i", payload.get());
    const auto bytes = items(get(encoded.get(), "bytes"));
    check(bytes.size() == 4 && has_integer(bytes.front(), 0x44) && has_integer(bytes.back(), 0x11),
          "RV64 encoding did not produce the expected little-endian bytes");

    auto call = object();
    put(call.get(), "instruction", string("call callee"));
    auto x86 = result("bekern.arch.amd64_encoding", "encode_x86", call.get());
    const auto relocations = items(get(x86.get(), "relocations"));
    check(text(get(x86.get(), "hex")) == "e800000000" && relocations.size() == 1 &&
          text(get(relocations.front(), "symbol")) == "callee" &&
          has_integer(get(relocations.front(), "addend"), -4),
          "AMD64 call did not preserve its PC-relative relocation");
    auto empty_x86 = result("bekern.arch.amd64_encoding", "encode_x86");
    check(items(get(empty_x86.get(), "bytes")).empty() && has_integer(get(empty_x86.get(), "width"), 4),
          "an empty word stream must encode to an empty byte stream");

    auto bfd = result("bekern.arch.bfd_targets", "list_bfd_targets");
    check(!items(get(bfd.get(), "targets")).empty(), "BFD targets must be discoverable");

    auto bit_operation = object();
    put(bit_operation.get(), "instruction", string("and_not rax, rbx, rcx"));
    auto and_not = result("bekern.arch.amd64_bitmanip", "lower_bmi", bit_operation.get());
    check(text(get(and_not.get(), "hex")) == "c4e2e0f2c1",
          "BMI lowering must encode ANDN with the selected registers");
    auto bmi = run("bekern.arch.amd64_bitmanip", "lower_bmi", payload.get());
    const auto *bmi_result = get(bmi.get(), "result");
    const auto bmi_diagnostics = items(get(bmi_result, "diagnostics"));
    check(text(get(bmi_result, "status")) == "error" && bmi_diagnostics.size() == 1 &&
              text(get(bmi_diagnostics.front(), "code")) == "invalid-input",
           "BMI lowering must reject a payload without selected instructions");

    auto frame = object();
    auto slots = array();
    for (const auto *name : {"a", "b", "c"})
        push(slots.get(), string(name));
    put(frame.get(), "slots", std::move(slots));
    put(frame.get(), "slot_size", integer(8));
    put(frame.get(), "stack_alignment", integer(16));
    auto lowered = result("bekern.codegen.frame_lowering", "compute_frame_size", frame.get());
    check(has_integer(get(lowered.get(), "size"), 32), "frame size did not honor stack alignment");
}

void test_rv64i_text()
{
    constexpr auto kernel = "bekern.arch.riscv64_encoding";
    constexpr auto operation = "encode_rv64i";
    // Cross-checked with LLVM MC, --triple=riscv64 -show-encoding.
    constexpr struct {
        const char *assembly;
        const char *hex;
    } cases[] = {
        {"add x31, a0, fp", "b30f8500"},
        {"addi a0, a1, -2048", "13850580"},
        {"srai x5, x6, 63", "9352f343"},
        {"sraiw a0, a1, 31", "1bd5f541"},
        {"ld a0, -8(sp)", "033581ff"},
        {"sd a0, -8(sp)", "233ca1fe"},
        {"beq a0, a1, -4", "e30eb5fe"},
        {"jal ra, -4", "eff0dfff"},
        {"lui a0, 0xfffff", "37f5ffff"},
        {"jalr x0, 0(ra)", "67800000"},
    };
    auto payload = object();
    for (const auto &test : cases) {
        put(payload.get(), "instruction", string(test.assembly));
        const auto output = result(kernel, operation, payload.get());
        check(text(get(output.get(), "hex")) == test.hex, test.assembly);
        const auto *evidence = get(output.get(), "evidence");
        check(text(get(evidence, "path")).starts_with(".aux/sources-of-truth/infobank/RISCV-Opdoes/"),
              "RV64I encoding lost its source evidence");
        check(items(get(output.get(), "relocations")).empty(), "numeric RV64I operands need no relocations");
    }
    put(payload.get(), "instruction", string("addi a0, a1, -2048"));
    const auto encoded = result(kernel, operation, payload.get());
    const auto *evidence = get(encoded.get(), "evidence");
    check(text(get(evidence, "path")).ends_with("/rv_i") &&
          has_integer(get(evidence, "line"), 21) &&
          has_integer(get(evidence, "base"), 0x13) &&
          has_integer(get(evidence, "mask"), 0x707f), "ADDI fixed-field evidence");
    for (const auto *invalid : {"add x32, a0, x1", "addi a0, a1, 2048", "slliw a0, a1, 32",
                                "beq a0, a1, 4096", "beq a0, a1, 3", "jal ra, label",
                                "sd a0, -8(sp", "lui a0, 0x100000", "mul a0, a1, a2"}) {
        put(payload.get(), "instruction", string(invalid));
        const auto output = run(kernel, operation, payload.get());
        check(text(get(get(output.get(), "result"), "status")) == "error", invalid);
    }
}

void test_native_artifacts()
{
    constexpr auto kernel = "bekern.codegen.binary_encoding";
    constexpr auto operation = "build_binary";
    auto payload = object();
    put(payload.get(), "target", string("amd64"));
    put(payload.get(), "assembly", string("ret\n"));
    put(payload.get(), "format", string("coff"));
    const auto invalid = run(kernel, operation, payload.get());
    check(text(get(get(invalid.get(), "result"), "status")) == "error", "accepted an unsupported format");
    put(payload.get(), "format", string("bin"));
#ifdef MLVM_HAVE_SANDSTONE
    constexpr struct {
        const char *target;
        const char *assembly;
        const char *hex;
        int machine;
    } cases[] = {
        {"amd64", ".text\n.globl answer\nanswer:\n mov rax, 42\n ret\n", "48c7c02a000000c3", 62},
        {"aarch64", ".text\n.globl answer\nanswer:\n nop\n ret\n", "1f2003d5c0035fd6", 183},
        {"riscv64", ".text\n.globl answer\nanswer:\n addi a0, a0, 1\n ret\n", "1305150067800000", 243},
    };
    for (const auto &test : cases) {
        put(payload.get(), "target", string(test.target));
        put(payload.get(), "assembly", string(test.assembly));
        put(payload.get(), "format", string("bin"));
        const auto flat = result(kernel, operation, payload.get());
        check(text(get(flat.get(), "provider")) == "sandstone" &&
              text(get(flat.get(), "hex")) == test.hex, test.target);
        put(payload.get(), "format", string("elf"));
        const auto elf = result(kernel, operation, payload.get());
        const auto bytes = items(get(elf.get(), "bytes"));
        check(text(get(elf.get(), "hex")).starts_with("7f454c46020101") && bytes.size() >= 64 &&
              has_integer(bytes[16], 1) && has_integer(bytes[18], test.machine) &&
              has_integer(bytes[19], 0), "invalid ELF64 target or object type");
    }
    put(payload.get(), "target", string("amd64"));
    put(payload.get(), "format", string("bin"));
    put(payload.get(), "assembly", string("call external_symbol\n"));
    const auto unresolved = run(kernel, operation, payload.get());
    check(text(get(get(unresolved.get(), "result"), "status")) == "error",
          "flat image accepted an unresolved symbol");
#else
    const auto missing = run(kernel, operation, payload.get());
    const auto diagnostics = items(get(get(missing.get(), "result"), "diagnostics"));
    check(diagnostics.size() == 1 && text(get(diagnostics.front(), "message")).find("unavailable") !=
          std::string_view::npos, "missing Sandstone must produce a diagnostic");
#endif
}

void test_control_flow()
{
    auto payload = object();
    auto blocks = array();
    auto entry = object();
    auto successors = array();
    push(successors.get(), string("exit"));
    push(successors.get(), string("unused"));
    put(entry.get(), "name", string("entry"));
    put(entry.get(), "successors", std::move(successors));
    put(entry.get(), "condition_literal", boolean(true));
    push(blocks.get(), std::move(entry));
    for (const auto *name : {"unused", "exit"}) {
        auto block = object();
        put(block.get(), "name", string(name));
        push(blocks.get(), std::move(block));
    }
    put(payload.get(), "blocks", std::move(blocks));

    auto folded = result("bekern.peephole.branch_folding", "fold_branch", payload.get());
    const auto folded_blocks = items(get(folded.get(), "blocks"));
    check(folded_blocks.size() == 3, "branch folding lost basic blocks");
    const auto folded_successors = items(get(folded_blocks.front(), "successors"));
    check(folded_successors.size() == 1 && text(folded_successors.front()) == "exit",
          "branch folding kept the untaken successor");

    auto layout = result("bekern.layout.block_placement", "reorder_basic_blocks", folded.get());
    const auto ordered = items(get(layout.get(), "blocks"));
    check(ordered.size() == 3 && text(get(ordered[1], "name")) == "exit",
          "block placement did not follow the CFG successor");
}

void test_dispatch_errors()
{
    check(!mlvm_bekern_run("langsys.ir.cfg_builder", nullptr, nullptr), "accepted a foreign kernel");
    check(!mlvm_bekern_run("bekern.arch.unknown", nullptr, nullptr), "accepted an unknown kernel");
    auto call = run("bekern.regalloc.live_interval", "unknown");
    const auto diagnostics = items(get(get(call.get(), "result"), "diagnostics"));
    check(diagnostics.size() == 1 && text(get(diagnostics.front(), "code")) == "unsupported-operation",
          "an unknown operation must return an unsupported-operation diagnostic");
}

void test_advertised_dispatch()
{
    for (const auto &entry : mlvm_catalog) {
        if (!std::string_view(entry.name).starts_with("bekern."))
            continue;
        for (size_t i = 0; i < entry.operation_count; ++i) {
            const auto operation = entry.operations[i];
            const auto envelope = run(entry.name, operation);
            const auto *response = get(envelope.get(), "result");
            const auto status = text(get(response, "status"));
            const auto diagnostics = items(get(response, "diagnostics"));
            const auto description = std::string(entry.name) + "." + operation;
            check(status == "ok" || (status == "error" && !diagnostics.empty()),
                  description + " must return a result or a diagnostic");
            for (const auto *diagnostic : diagnostics)
                check(text(get(diagnostic, "code")) != "unsupported-operation",
                      description + " is advertised but not recognized");
        }
    }
}

void test_universal_selection()
{
    auto payload = object();
    auto program = object();
    auto operations = array();
    for (const auto *name : {"mul", "add"}) {
        auto operation = object();
        put(operation.get(), "id", string(name));
        put(operation.get(), "opcode", string(name));
        push(operations.get(), std::move(operation));
    }
    put(program.get(), "operations", std::move(operations));
    put(payload.get(), "program", std::move(program));

    auto matches = array();
    for (const auto *name : {"mul", "add", "madd"}) {
        auto candidate = object();
        put(candidate.get(), "id", string(name));
        auto covers = array();
        const bool fused = std::string_view(name) == "madd";
        push(covers.get(), string(fused ? "mul" : name));
        if (fused)
            push(covers.get(), string("add"));
        put(candidate.get(), "covers", std::move(covers));
        put(candidate.get(), "cost", integer(fused ? 1 : 2));
        push(matches.get(), std::move(candidate));
    }
    put(payload.get(), "matches", std::move(matches));
    auto selected = result("bekern.isel.instruction_selection", "cover_dag", payload.get());
    const auto selected_matches = items(get(selected.get(), "selected_matches"));
    check(text(get(selected.get(), "status")) == "sat" &&
          selected_matches.size() == 1 && text(selected_matches.front()) == "madd",
          "universal selection did not choose the cheaper fused match");
}

} // namespace

int main()
{
    test_machine_ir();
    test_selection_order_and_rules();
    test_target_operations();
    test_rv64i_text();
    test_native_artifacts();
    test_control_flow();
    test_dispatch_errors();
    test_advertised_dispatch();
    test_universal_selection();
}
