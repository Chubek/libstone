#include "MLVM/backend/detail.hpp"

#include <cstdlib>
#include <iostream>

using namespace mlvm::bekern::detail;

static void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

static Value range(const char *name, int start, int end)
{
    auto result = object();
    put(result.get(), "name", string(name));
    put(result.get(), "start", integer(start));
    put(result.get(), "end", integer(end));
    return result;
}

static Value insn(const char *def, const char *use)
{
    auto result = object();
    put(result.get(), "opcode", string("op"));
    if (*def) put(result.get(), "def", string(def));
    if (*use) put(result.get(), "use", string(use));
    return result;
}

int main()
{
    auto payload = object();
    auto ranges = array();
    push(ranges.get(), range("a", 0, 0));
    push(ranges.get(), range("b", 0, 3));
    push(ranges.get(), range("c", 1, 2));
    push(ranges.get(), range("d", 5, 5));
    put(payload.get(), "live_ranges", std::move(ranges));
    put(payload.get(), "register_count", integer(2));
    auto scan = regalloc("", "scan_allocate", payload.get(), nullptr);
    auto assignment = get(scan.get(), "assignment");
    check(text(get(assignment, "b")) != text(get(assignment, "c")),
          "overlapping ranges share a register");
    auto graph = regalloc("", "build_interference", payload.get(), nullptr);
    check(get(get(graph.get(), "graph"), "d") != nullptr, "isolated node omitted");
    auto color = regalloc("", "color_graph", payload.get(), nullptr);
    check(get(get(color.get(), "assignment"), "d") != nullptr, "isolated node unassigned");
    put(payload.get(), "register_count", integer(1));
    color = regalloc("", "color_graph", payload.get(), nullptr);
    check(!items(get(color.get(), "spills")).empty(), "graph spills omitted");

    auto program = object();
    auto instructions = array();
    push(instructions.get(), insn("x", ""));
    push(instructions.get(), insn("y", "x"));
    push(instructions.get(), insn("x", ""));
    put(program.get(), "instructions", std::move(instructions));
    auto scheduled = schedule("", "schedule_dag", program.get(), nullptr);
    const auto order = items(get(scheduled.get(), "order"));
    check(order.size() == 3 && order[1]->as.integer == 1 && order[2]->as.integer == 2,
          "scheduler violated an anti-dependency");
    put(program.get(), "latency", integer(3));
    auto stalled = schedule("", "insert_stalls", program.get(), nullptr);
    const auto output = items(get(stalled.get(), "instructions"));
    check(output.size() == 6 && text(get(output[3], "opcode")) == "nop" &&
          text(get(output[4], "def")) == "y", "incorrect stall count");
}
