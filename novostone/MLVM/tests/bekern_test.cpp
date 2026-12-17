#include "MLVM/bekern/bekern.h"
#include "MLVM/bekern/detail.hpp"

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
    check(text(get(items(get(payload.get(), "instructions"))[1], "opcode")) == "add",
          "BEKERN mutated caller data");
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
            const auto diagnostics = items(get(get(envelope.get(), "result"), "diagnostics"));
            for (const auto *diagnostic : diagnostics)
                check(text(get(diagnostic, "code")) != "unimplemented-operation",
                      std::string(entry.name) + "." + operation + " did not dispatch to a native implementation");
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
    test_target_operations();
    test_control_flow();
    test_dispatch_errors();
    test_advertised_dispatch();
    test_universal_selection();
}
