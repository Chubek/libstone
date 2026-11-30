#include "../../tests/test.hpp"
#include "../cesk_theta.hpp"
#include "../jit.hpp"

#include <array>
#include <fstream>

namespace {

using namespace limestone;
using namespace traceml;
using trace_ir::Inst;
using trace_ir::Op;
using trace_ir::Trace;
using Code = Error::Code;
constexpr auto native = jit::Target::Amd64SysV;

jit::TraceContext context(cesk_theta::MachineState& state) {
  return {state.store.data(), state.store.size(), state.stack.data(), state.stack.size()};
}

void compare(const Trace& trace, const jit::CompiledTrace& compiled, cesk_theta::MachineState expected) {
  auto actual = expected;
  auto ctx = context(actual);
  const auto portable = trace_ir::run(trace, expected);
  const auto result = jit::run(compiled, ctx);
  if (!portable) {
    fails(result, portable.error().code);
  } else {
    const auto& p = portable.value();
    const auto n = take(result);
    CHECK(n.kind == (p.kind == trace_ir::RunKind::Completed
                        ? jit::OutcomeKind::Completed : jit::OutcomeKind::GuardExit));
    CHECK(n.result == p.result);
    CHECK(n.guard_id == p.guard_id);
    CHECK(n.resume_pc == p.resume_pc);
  }
  CHECK(actual.store == expected.store);
  CHECK(actual.stack == expected.stack);
}

void arithmetic() {
  constexpr int64_t min = std::numeric_limits<int64_t>::min();
  constexpr int64_t max = std::numeric_limits<int64_t>::max();
  constexpr std::array binary{
      Op::Add, Op::Sub, Op::Mul, Op::Div, Op::Mod, Op::Eq, Op::Ne, Op::Lt, Op::Le, Op::Gt, Op::Ge,
      Op::And, Op::Or, Op::BitAnd, Op::BitOr, Op::BitXor, Op::Shl, Op::Shr};
  constexpr std::array<std::pair<int64_t, int64_t>, 8> operands{{
      {min, -1}, {max, 1}, {-13, 4}, {13, -4}, {0, 0}, {17, 63}, {2, 64}, {-17, 0}}};
  for (Op op : binary) {
    const Trace trace{
        .code = {{Op::LoadSlot, 1, {}, 0}, {Op::LoadStack, 2, {}, 0},
                 {op, 3, {1, 2}}, {Op::StoreSlot, 0, {3}, 1}, {Op::Return, 0, {3}}},
        .guards = {}, .next_vreg = 4};
    const auto compiled = take(jit::compile(trace, native));
    for (const auto& [lhs, rhs] : operands) {
      cesk_theta::MachineState state;
      state.store = {lhs, 99};
      state.stack = {rhs};
      compare(trace, compiled, std::move(state));
    }
  }
  const Trace unary{
      .code = {{Op::ConstInt, 1, {}, min}, {Op::Neg, 2, {1}}, {Op::Copy, 3, {2}},
               {Op::ConstBool, 4, {}, -1}, {Op::Not, 5, {4}}, {Op::StoreStack, 0, {5}, 0},
               {Op::Return, 0, {3}}},
      .guards = {}, .next_vreg = 6};
  cesk_theta::MachineState state;
  state.stack = {99};
  compare(unary, take(jit::compile(unary, native)), state);

  const Trace divide_by_zero{
      .code = {{Op::ConstInt, 1, {}, 42}, {Op::ConstInt, 2, {}, 0},
               {Op::StoreSlot, 0, {1}, 0}, {Op::Div, 3, {1, 2}},
               {Op::StoreSlot, 0, {3}, 1}, {Op::Return, 0, {3}}},
      .guards = {}, .next_vreg = 4};
  state.store = {-1, -2};
  compare(divide_by_zero, take(jit::compile(divide_by_zero, native)), state);
}

void guards() {
  constexpr auto sparse_id = std::numeric_limits<uint32_t>::max();
  const Trace trace{
      .code = {{Op::LoadSlot, 1, {}, 0}, {Op::ConstInt, 2, {}, -7},
               {Op::StoreStack, 0, {2}, 0}, {Op::GuardTrue, 0, {1}, 0, 0.0, sparse_id},
               {Op::Guard, 0, {1}, -1, 0.0, 2}, {Op::Return, 0, {1}}},
      .guards = {{sparse_id, 3, 51, 0, {{2, 1, 1, true, true}}},
                 {2, 4, 19, 0, {}}},
      .next_vreg = 3};
  auto original = take(jit::compile(trace, native));
  const auto copied = original;
  original = {};
  CHECK(copied.target() == native && !copied.code().empty());
  CHECK(copied.disassembly().find("guard_true") != std::string_view::npos);
  CHECK(copied.resume_pcs().size() == 2 && copied.resume_pcs()[0] == 19 && copied.resume_pcs()[1] == 51);
  for (int64_t input : {0, 1, -1}) {
    cesk_theta::MachineState state;
    state.store = {input, 4};
    state.stack = {4, 4};
    compare(trace, copied, state);
  }
  // Bounds failure in later recovery destinations must not commit the valid
  // first recovery write. The prior ordinary StoreStack still takes effect.
  cesk_theta::MachineState short_stack;
  short_stack.store = {0, 4};
  short_stack.stack = {4};
  compare(trace, copied, short_stack);

  auto exit = trace;
  exit.code.back() = {Op::Exit, 0, {}, 2};
  cesk_theta::MachineState state;
  state.store = {-1, 4};
  state.stack = {4, 4};
  compare(exit, take(jit::compile(exit, native)), state);

  auto zero_guard = trace;
  zero_guard.code[3].aux = 0;
  zero_guard.guards[0].id = 0;
  fails(jit::compile(zero_guard, native), Code::InvalidArgument);
}

void bounds_and_limits() {
  const Trace trace{
      .code = {{Op::LoadStack, 1, {}, 0}, {Op::StoreSlot, 0, {1}, 0},
               {Op::StoreStack, 0, {1}, 1}, {Op::Finish, 0, {}}},
      .guards = {}, .next_vreg = 2};
  const auto compiled = take(jit::compile(trace, native));
  cesk_theta::MachineState state;
  compare(trace, compiled, state);
  state.stack = {-123};
  compare(trace, compiled, state);
  state.store = {2};
  compare(trace, compiled, state);
  state.stack.push_back(0);
  compare(trace, compiled, state);
  auto missing_pointer = context(state);
  missing_pointer.stack = nullptr;
  fails(jit::run(compiled, missing_pointer), Code::Conflict);

  auto huge_slot = trace;
  huge_slot.code[1].imm = std::numeric_limits<int64_t>::max();
  compare(huge_slot, take(jit::compile(huge_slot, native)), state);

  jit::CompileOptions limited;
  limited.limits.stack_bytes = 15;
  fails(jit::compile(trace, native, limited), Code::ResourceLimit);
  limited.limits.stack_bytes = 16;
  limited.limits.code_bytes = compiled.code().size() - 1;
  fails(jit::compile(trace, native, limited), Code::ResourceLimit);
  limited.limits.code_bytes += 1;
  CHECK(take(jit::compile(trace, native, limited)).code().size() == compiled.code().size());

  auto excess_steps = trace;
  excess_steps.code[0].skipped_before = trace_ir::TraceRuntime{}.step_limit;
  fails(jit::compile(excess_steps, native), Code::ResourceLimit);
  auto malformed = trace;
  malformed.code[1].inputs.clear();
  fails(jit::compile(malformed, native), Code::InvalidArgument);
  auto recorded = trace;
  recorded.recorded_steps = 1;
  fails(jit::compile(recorded, native), Code::Unsupported);
  auto unsupported = trace;
  unsupported.code[0] = {Op::Call, 1, {}};
  fails(jit::compile(unsupported, native), Code::Unsupported);
  unsupported = trace;
  unsupported.code.back() = {Op::Jump, 0, {}, 0};
  fails(jit::compile(unsupported, native), Code::Unsupported);
  fails(jit::run(jit::CompiledTrace{}, missing_pointer), Code::InvalidArgument);
}

void permissions() {
#ifdef __linux__
  const Trace trace{.code = {{Op::Finish, 0, {}}}, .guards = {}};
  const auto compiled = take(jit::compile(trace, native));
  std::ifstream maps("/proc/self/maps");
  if (!maps) return;
  const auto address = reinterpret_cast<uintptr_t>(compiled.code().data());
  std::string line;
  while (std::getline(maps, line)) {
    const auto dash = line.find('-');
    const auto space = line.find(' ', dash);
    const auto start = std::stoull(line.substr(0, dash), nullptr, 16);
    const auto end = std::stoull(line.substr(dash + 1, space - dash - 1), nullptr, 16);
    if (address >= start && address < end) {
      CHECK(line.substr(space + 1, 3) == "r-x");
      return;
    }
  }
  CHECK(false);
#endif
}

} // namespace

int main() {
  return test_main([] {
    CHECK(!jit::available(jit::Target::Portable));
    fails(jit::compile({}, jit::Target::Portable), Code::Unsupported);
    if (!jit::available(native)) {
      fails(jit::compile({}, native), Code::Unsupported);
      return;
    }
    arithmetic();
    guards();
    bounds_and_limits();
    permissions();
  });
}
