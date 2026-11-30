#include "cesk_theta.hpp"
#include "trace_ir.hpp"
#include "../../tests/test.hpp"

#ifdef TRACEML_W6_HAS_JIT
#include "jit.hpp"
#endif

#include <array>
#include <bit>
#include <random>

namespace cesk = limestone::traceml::cesk_theta;
namespace ir = limestone::traceml::trace_ir;

namespace {

constexpr uint64_t seed = 0xfc8a1b5ed2ab4709;
constexpr uint32_t guard_id = 37;
constexpr size_t resume_pc = 91;

ir::Trace make_trace() {
  using enum ir::Op;
  ir::Trace trace;
  trace.next_vreg = 10;
  trace.code = {
      {LoadSlot, 1, {}, 0},
      {LoadStack, 2, {}, 0},
      {ConstInt, 3, {}, 1},
      {ConstInt, 4, {}, 2},
      {Add, 5, {3, 4}},
      {Mul, 6, {2, 5}},
      {Add, 7, {1, 6}},
      {StoreSlot, 0, {7}, 1},
      {LoadStack, 8, {}, 1},
      {GuardTrue, 0, {8}, 0, 0, guard_id},
      {Copy, 9, {7}},
      {StoreStack, 0, {9}, 1},
      {Return, 0, {9}},
  };
  trace.guards = {{guard_id, 9, resume_pc, 0, {{.vreg = 6, .is_stack = true}}}};
  return trace;
}

void check_portable(const ir::TraceRun& run, const cesk::MachineState& state,
                    const cesk::MachineState& input) {
  const bool exits = input.stack[1] == 0;
  const auto product = std::bit_cast<int64_t>(std::bit_cast<uint64_t>(input.stack[0]) * 3);
  const auto sum = std::bit_cast<int64_t>(std::bit_cast<uint64_t>(input.store[0]) +
                                         std::bit_cast<uint64_t>(product));
  CHECK(state.store == std::vector<int64_t>({input.store[0], sum}));
  if (exits) {
    CHECK(run.kind == ir::RunKind::GuardExit && run.guard_id == guard_id && run.resume_pc == resume_pc);
    CHECK(state.pc == resume_pc);
    CHECK(state.stack == std::vector<int64_t>({product, 0}));
  } else {
    CHECK(run.kind == ir::RunKind::Completed && run.result == sum);
    CHECK(state.stack == std::vector<int64_t>({input.stack[0], sum}));
  }
}

template<class Check>
void cases(const ir::Trace& trace, Check check) {
  std::mt19937_64 random(seed);
  for (size_t index = 0; index < 128; ++index) {
    cesk::MachineState input;
    const auto left = std::bit_cast<int64_t>(uint64_t{random()});
    const auto right = std::bit_cast<int64_t>(uint64_t{random()});
    input.store = {left, -42};
    input.stack = {right, static_cast<int64_t>(index % 3) - 1};
    try {
      auto state = input;
      const auto run = take(ir::run(trace, state));
      check_portable(run, state, input);
      check(input, state, run);
    } catch (const std::exception& error) {
      throw std::runtime_error("seed 0xfc8a1b5ed2ab4709, case " + std::to_string(index) +
                               ": " + error.what());
    }
  }
}

ir::Trace optimized_trace(const ir::Trace& trace) {
  auto optimized = trace;
  const auto report = ir::optimize(optimized);
  CHECK(report.constants_folded > 0 && report.copies_propagated > 0);
  CHECK(optimized.code.size() < trace.code.size());
  take(ir::verify(optimized));
  return optimized;
}

void check_optimized() {
  const auto trace = make_trace();
  take(ir::verify(trace));
  const auto optimized = optimized_trace(trace);
  cases(trace, [&](const auto& input, const auto& state, const auto& run) {
    auto actual = input;
    const auto outcome = take(ir::run(optimized, actual));
    CHECK(actual == state);
    CHECK(outcome.steps == run.steps && outcome.kind == run.kind && outcome.result == run.result);
    CHECK(outcome.guard_id == run.guard_id && outcome.resume_pc == run.resume_pc);
  });
}

#ifdef TRACEML_W6_HAS_JIT
namespace jit = limestone::traceml::jit;
constexpr auto target = jit::Target::Amd64SysV;

void check_native() {
  const auto trace = optimized_trace(make_trace());
  const auto compiled = take(jit::compile(trace, target));
  cases(trace, [&](const auto& input, const auto& state, const auto& run) {
    auto store = input.store;
    auto stack = input.stack;
    std::array<int64_t, 64> scratch{};
    jit::TraceContext context{store.data(), store.size(), stack.data(), stack.size(),
                              scratch.data(), scratch.size()};
    const auto outcome = take(jit::run(compiled, context));
    CHECK(store == state.store && stack == state.stack);
    if (run.kind == ir::RunKind::GuardExit) {
      CHECK(outcome.kind == jit::OutcomeKind::GuardExit);
      CHECK(outcome.guard_id == run.guard_id && outcome.resume_pc == run.resume_pc);
    } else {
      CHECK(outcome.kind == jit::OutcomeKind::Completed && outcome.result == run.result);
    }
  });

  std::array<int64_t, 64> scratch{};
  jit::TraceContext too_short;
  too_short.scratch = scratch.data();
  too_short.scratch_size = scratch.size();
  fails(jit::run(compiled, too_short), limestone::Error::Code::Conflict);

  ir::Trace foreign;
  foreign.next_vreg = 2;
  foreign.code = {{ir::Op::Call, 1, {}}, {ir::Op::Return, 0, {1}}};
  take(ir::verify(foreign));
  fails(jit::compile(foreign, target), limestone::Error::Code::Unsupported);
  ir::TraceRuntime portable;
  portable.call = [](uint32_t id, std::span<const int64_t> args) {
    CHECK(id == 0 && args.empty());
    return limestone::Result<int64_t>::ok(42);
  };
  cesk::MachineState state;
  const auto fallback = take(ir::run(foreign, state, portable));
  CHECK(fallback.kind == ir::RunKind::Completed && fallback.result == 42);
}
#endif

} // namespace

int main(int argc, char** argv) {
#ifdef TRACEML_W6_HAS_JIT
  if (argc == 2 && std::string_view(argv[1]) == "--amd64") {
    if (!jit::available(target)) {
      std::cout << "AMD64 System V native trace backend unavailable\n";
      return 77;
    }
    return test_main(check_native);
  }
#else
  (void)argv;
#endif
  return test_main([&] {
    CHECK(argc == 1);
    check_optimized();
  });
}
