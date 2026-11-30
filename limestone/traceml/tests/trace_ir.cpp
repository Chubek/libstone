#include "tracer.hpp"

#include <cstdlib>
#include <iostream>
#include <limits>

namespace {

namespace ir = limestone::traceml::trace_ir;
namespace cesk = limestone::traceml::cesk_theta;
using limestone::Error;
using ir::Op;

void check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << message << '\n';
    std::exit(1);
  }
}

ir::Inst inst(Op op, uint32_t dst = 0, std::vector<uint32_t> inputs = {},
              int64_t imm = 0, uint32_t aux = 0) {
  return {op, dst, std::move(inputs), imm, 0.0, aux};
}

void optimizer_preserves_effects() {
  ir::Trace trace;
  trace.next_vreg = 9;
  trace.code = {
    inst(Op::ConstInt, 1, {}, std::numeric_limits<int64_t>::max()),
    inst(Op::ConstInt, 2, {}, 1),
    inst(Op::Add, 3, {1, 2}),
    inst(Op::Copy, 4, {3}),
    inst(Op::GuardTrue, 0, {2}, 0, 4),
    inst(Op::StoreSlot, 0, {4}),
    inst(Op::Call, 5, {4}, 2),
    inst(Op::LoadStack, 6),
    inst(Op::Guard, 0, {6}, 7, 11),
    inst(Op::LoadSlot, 7),
    inst(Op::Copy, 8, {7}),
    inst(Op::Return, 0, {8}),
  };
  trace.guards = {{4, 4, 123, 0, {}}, {11, 8, 345, 0, {{4, 1, 0, true, true}}}};
  check(bool(ir::verify(trace)), "valid trace rejected");

  auto optimized = trace;
  const auto report = ir::optimize(optimized);
  check(report.constants_folded == 1 && report.copies_propagated == 4 &&
        report.dead_operations == 4 && report.redundant_guards == 1, "optimizer missed opportunities");
  check(optimized.guards.size() == 1 && ir::print(optimized).find("resume=345") != std::string::npos,
        "guard metadata was lost");
  const auto once = ir::print(optimized);
  ir::optimize(optimized);
  check(once == ir::print(optimized), "optimization is not idempotent");

  for (const int64_t flag : {7, 8}) {
    for (size_t budget = 0; budget <= trace.code.size(); ++budget) {
      cesk::MachineState before, after;
      before.store = {9, 10};
      before.stack = {flag};
      after = before;
      std::vector<int64_t> unoptimized_calls, optimized_calls;
      const auto execute = [&](const ir::Trace& input, cesk::MachineState& state,
                               std::vector<int64_t>& calls) {
        ir::TraceRuntime runtime;
        runtime.step_limit = budget;
        runtime.call = [&](uint32_t number, std::span<const int64_t> args) {
          check(number == 2 && args.size() == 1, "foreign calling convention changed");
          calls.push_back(args[0]);
          return limestone::Result<int64_t>::ok(99);
        };
        return ir::run(input, state, runtime);
      };
      const auto a = execute(trace, before, unoptimized_calls);
      const auto b = execute(optimized, after, optimized_calls);
      check(bool(a) == bool(b) && before == after && unoptimized_calls == optimized_calls,
            "optimized effects or budget changed");
      if (a) {
        check(a.value().steps == b.value().steps &&
              a.value().guard_id == b.value().guard_id &&
              a.value().resume_pc == b.value().resume_pc &&
              a.value().result == b.value().result, "optimized result changed");
      } else {
        check(a.error().code == b.error().code, "optimized error code changed");
      }
      if (budget == trace.code.size()) {
        const auto wrapped = std::numeric_limits<int64_t>::min();
        check(unoptimized_calls == std::vector<int64_t>{wrapped}, "observable call was skipped");
        if (flag == 7) {
          check(b.value().kind == ir::RunKind::Completed && b.value().result == wrapped,
                "wrong completed result");
        } else {
          check(b.value().kind == ir::RunKind::GuardExit && after.pc == 345 &&
                after.store[1] == wrapped && after.stack[0] == wrapped, "incorrect recovery");
        }
      }
    }
  }
}

void verifier_and_traps() {
  ir::Trace trace;
  trace.next_vreg = 4;
  trace.code = {
    inst(Op::ConstInt, 1, {}, std::numeric_limits<int64_t>::min()),
    inst(Op::ConstInt, 2, {}, -1),
    inst(Op::StoreSlot, 0, {2}),
    inst(Op::Div, 3, {1, 2}),
    inst(Op::Return, 0, {2}),
  };
  check(ir::optimize(trace).dead_operations == 0, "dead trapping operation was removed");
  cesk::MachineState state;
  state.store = {0};
  const auto trapped = ir::run(trace, state);
  check(!trapped && trapped.error().code == Error::Code::InvalidArgument && state.store[0] == -1,
        "trapping division did not preserve preceding effect");
  trace.code[3].op = Op::Mod;
  check(!ir::run(trace, state), "invalid signed remainder succeeded");
  trace.code[3].op = Op::Shl;
  check(!ir::run(trace, state), "invalid signed shift succeeded");
  trace.code[3].op = Op::ConstFloat;
  check(ir::verify(trace).error().code == Error::Code::Unsupported, "reserved opcode accepted");
  trace.code[3] = inst(Op::Add, 3, {1, 4});
  check(!ir::verify(trace), "undefined register accepted");
  trace.code[3] = inst(Op::Add, 2, {1, 2});
  check(!ir::verify(trace), "duplicate definition accepted");

  trace.code = {inst(Op::ConstInt, 1, {}, 42), inst(Op::Exit, 0, {}, 3)};
  trace.guards = {{3, 1, 99, 0, {{1, 0, 0, true, true}}}};
  state.store = {7};
  const auto bounds = ir::run(trace, state);
  check(!bounds && bounds.error().code == Error::Code::Conflict &&
        state.store == std::vector<cesk::Cell>{7} && state.pc == 0, "recovery preflight was partial");
  trace.guards[0].code_index = 0;
  check(!ir::verify(trace), "orphan exit metadata accepted");

  trace.guards.clear();
  trace.code = {inst(Op::Jump, 0, {}, 0)};
  ir::TraceRuntime runtime;
  runtime.step_limit = 2;
  const auto backedge = ir::run(trace, state, runtime);
  check(!backedge && backedge.error().code == Error::Code::ResourceLimit, "loop ignored trace budget");
}

std::vector<cesk::StepObservation> loop() {
  using cesk::Opcode;
  return {
    {4, 5, {Opcode::Load, 0}, {}},
    {5, 6, {Opcode::Constant, 1}, {}},
    {6, 7, {Opcode::Sub}, {}},
    {7, 8, {Opcode::Store, 0}, {}},
    {8, 9, {Opcode::Load, 0}, {}},
    {9, 10, {Opcode::Print}, {}},
    {10, 11, {Opcode::Load, 0}, {}},
    {11, 12, {Opcode::Test}, {}},
    {12, 4, {Opcode::Branch, 4, 13}, cesk::Guard{cesk::GuardKind::Branch, 1}},
  };
}

void recorded_iteration() {
  const auto path = loop();
  auto built = ir::build_trace(7, 4, path);
  check(bool(built), "closed path did not lower");
  ir::optimize(built.value());
  cesk::MachineState state;
  state.pc = 4;
  state.environment = {1};
  state.store = {91, 2};
  state.stack = {31}; // Caller operand below this frame.
  state.continuations = {{3, 1, {0}}};
  const auto once = ir::run(built.value(), state);
  check(once && once.value().kind == ir::RunKind::Completed && state.pc == 4 &&
        state.store == std::vector<cesk::Cell>{91, 1} && state.flag && state.output == 1,
        "completed trace iteration did not update live lexical binding and effects");
  const auto exit = ir::run(built.value(), state);
  check(exit && exit.value().kind == ir::RunKind::GuardExit && exit.value().resume_pc == 12 &&
        state.pc == 12 && state.store[1] == 0 && !state.flag && state.output == 0 &&
        state.stack == std::vector<cesk::Cell>{31}, "branch exit did not preserve committed prefix");

  // A trace instruction limit may interrupt between guest steps.
  const auto small_path = std::vector<cesk::StepObservation>{
    {0, 1, {cesk::Opcode::Print}, {}}, {1, 0, {cesk::Opcode::Jump, 0}, {}},
  };
  const auto printing = ir::build_trace(8, 0, small_path);
  check(bool(printing), "print loop did not lower");
  state = {};
  state.stack = {8};
  ir::TraceRuntime runtime;
  runtime.step_limit = 3; // enough for LoadOperand/SetOutput/Drop, short of Advance
  const auto limited = ir::run(printing.value(), state, runtime);
  check(!limited && limited.error().code == Error::Code::ResourceLimit &&
        state.output == 0 && state.stack == std::vector<cesk::Cell>{8}, "partially committed guest step");

  ir::TraceRecorder recorder({2, path.size(), 2, 3});
  recorder.observe(path.back());
  recorder.observe(path.back());
  recorder.observe({4, 5, {cesk::Opcode::MakeTuple, 1}, {}});
  check(recorder.traces().empty() && recorder.abandoned_recordings() == 1,
        "unsupported recording did not back off");
  for (int i = 0; i < 3; ++i) recorder.observe(path.back());
  check(recorder.traces().empty(), "backoff ignored");
  recorder.observe(path.back());
  for (const auto& step : path) recorder.observe(step);
  check(recorder.traces().size() == 1 && recorder.traces()[0].recorded_steps == path.size(),
        "recorder did not retry and publish a verified trace");
}

void observe_cesk_execution() {
  using cesk::Opcode;
  const cesk::Program program{
    {Opcode::Constant, 4}, {Opcode::Lambda, 4}, {Opcode::Apply1}, {Opcode::Stop},
    {Opcode::Load}, {Opcode::Constant, 1}, {Opcode::Sub}, {Opcode::Store},
    {Opcode::Load}, {Opcode::Print}, {Opcode::Load}, {Opcode::Test},
    {Opcode::Branch, 4, 13}, {Opcode::Load}, {Opcode::Return},
  };
  ir::TraceRecorder recorder({1, 20, 4, 4});
  std::optional<cesk::MachineState> entry, first_iteration, last_entry, guard_state;
  bool saw_prebound_replay = false;
  cesk::ExecutionOptions options;
  options.hot_threshold = 1;
  options.step_observer = [&](const cesk::StepObservation& step) {
    recorder.observe(step);
    check(step.state && step.state->pc == step.successor, "observer did not provide committed state");
    saw_prebound_replay |= step.traced;
    if (step.successor == 4 && step.instruction.opcode != Opcode::Stop) {
      if (!entry) entry = *step.state;
      else if (!first_iteration) first_iteration = *step.state;
      last_entry = *step.state;
    }
    if (step.successor == 12 && !step.state->flag) guard_state = *step.state;
  };
  const auto full = cesk::execute(program, {}, options);
  check(full && saw_prebound_replay && recorder.traces().size() == 1 &&
        entry && first_iteration && last_entry && guard_state, "real CESK trace observation failed");
  const auto& trace = recorder.traces().front();
  const auto completed = ir::run(trace, *entry);
  check(completed && completed.value().kind == ir::RunKind::Completed && *entry == *first_iteration,
        "structured replay disagrees with committed CESK iteration");
  const auto exited = ir::run(trace, *last_entry);
  check(exited && exited.value().kind == ir::RunKind::GuardExit && *last_entry == *guard_state,
        "structured guard disagrees with pre-branch CESK state");

  first_iteration->typed_closures = true;
  const auto tagged = ir::run(trace, *first_iteration);
  check(!tagged && tagged.error().code == Error::Code::Unsupported, "typed CESK closure mode accepted");
}

} // namespace

int main() {
  optimizer_preserves_effects();
  verifier_and_traps();
  recorded_iteration();
  observe_cesk_execution();
}
