#include "../cesk_theta.hpp"
#include "../jit.hpp"
#include "../../tests/test.hpp"

#include <array>

namespace cesk = limestone::traceml::cesk_theta;
namespace jit = limestone::traceml::jit;
using namespace limestone;
using enum cesk::Opcode;

namespace {

// The caller keeps a tagged tuple below the active frame. The loop alternates
// two paths, commits a store and Print before the exit guard, and eventually
// leaves the loop with one operand still live.
const cesk::Program alternate{
  {Constant, 99}, {MakeTuple, 1}, {Constant, 12}, {Lambda, 6}, {Apply1}, {Stop},
  // 6: leave one operand live across both conditional guards.
  {Load, 0}, {Dup}, {Print}, {Dup}, {Test}, {Branch, 12, 24},
  {Dup}, {Constant, 1}, {BitAnd}, {Test}, {Branch, 17, 18},
  {Jump, 19}, {Jump, 19},
  {Constant, 1}, {Sub}, {Store, 0}, {Jump, 6}, {Stop},
  {Return},
};

cesk::ExecutionOptions policy() {
  cesk::ExecutionOptions options;
  options.typed_closures = true;
  options.hot_threshold = 1;
  options.bridge_threshold = 1;
  return options;
}

void bridge_and_recovery() {
  auto options = policy();
  auto cold = options;
  cold.hot_threshold = 0;
  const auto baseline = take(cesk::execute(alternate, {}, cold));
  CHECK(baseline.state.stack == std::vector<cesk::Cell>({0, 0}));
  CHECK(baseline.state.stack_tags.at(0) == cesk::MachineState::ValueKind::Heap);

  const auto portable = take(cesk::execute(alternate, {}, options));
  CHECK(portable.state == baseline.state);
  CHECK(portable.steps == baseline.steps);
  CHECK(portable.installed_bridges == 1 && portable.bridge_entries > 0);

  options.native_loops = true;
  const auto native = take(cesk::execute(alternate, {}, options));
  CHECK(native.state == portable.state);
  CHECK(native.steps == portable.steps);
  CHECK(native.side_exits == portable.side_exits);
  CHECK(native.bridge_entries == portable.bridge_entries);
  CHECK(native.steps == native.interpreted_steps + native.traced_steps);
  if (jit::available(jit::Target::Amd64SysV)) {
    CHECK(native.native_compilations == 2);
    CHECK(native.native_entries > 0 && native.native_steps > 0);
  } else {
    CHECK(!native.native_steps && native.native_rejections == 2);
  }

  for (const auto boundary : {size_t{38}, size_t{67}, baseline.steps - 1}) {
    cold.suspend_after_steps = options.suspend_after_steps = boundary;
    const auto suspended = take(cesk::execute(alternate, {}, options));
    const auto expected = take(cesk::execute(alternate, {}, cold));
    CHECK(suspended.suspended == cesk::SuspendReason::Budget);
    CHECK(suspended.state == expected.state);
    options.suspend_after_steps = 0;
    CHECK(take(cesk::resume(suspended, options)).state == baseline.state);
  }

  size_t observations = 0, polls = 0;
  options.step_observer = [&](const auto&) { ++observations; };
  options.cancelled = [&] { ++polls; return false; };
  const auto observed = take(cesk::execute(alternate, {}, options));
  CHECK(!observed.native_entries);
  CHECK(observed.state == baseline.state && observations == baseline.steps && polls == baseline.steps);
}

void native_fault_replays_only_private_state() {
  const cesk::Program tape{
    {Constant, 3}, {Lambda, 4}, {Apply1}, {Stop},
    {Load, 0}, {Dup}, {Print}, {Constant, 1}, {Sub}, {Store, 0},
    {Constant, 10}, {Load, 0}, {Div}, {Drop}, {Jump, 4},
  };
  auto options = policy();
  const auto plain = cesk::execute(tape, {}, options);
  options.native_loops = true;
  const auto native = cesk::execute(tape, {}, options);
  fails(plain, Error::Code::InvalidArgument);
  fails(native, Error::Code::InvalidArgument);
  CHECK(native.error().message == plain.error().message);
  CHECK(native.error().message.find("pc 12: invalid signed division") != std::string::npos);
}

void native_segments_keep_heap_and_continuations_live() {
  const cesk::Program tape{
    {Constant, 16}, {Lambda, 4}, {Apply1}, {Stop},
    {Constant, 99}, {MakeTuple, 1}, {Dup}, {Print},
    {Load, 0}, {MakeTuple, 1}, {TupleGet, 0}, {Constant, 1}, {CheckedSub},
    {Dup}, {Store, 0}, {Test}, {Branch, 8, 17}, {Load, 0}, {Return},
  };
  auto options = policy();
  options.collect_on_pressure = true;
  options.limits.heap = 2;
  auto plain = take(cesk::execute(tape, {}, options));
  CHECK(plain.state.output_kind == cesk::MachineState::ValueKind::Heap);
  options.native_loops = true;
  auto hybrid = take(cesk::execute(tape, {}, options));
  CHECK(plain.state == hybrid.state && plain.steps == hybrid.steps);
  CHECK(plain.side_exits == hybrid.side_exits && plain.collections == hybrid.collections);
  if (jit::available(jit::Target::Amd64SysV)) {
    CHECK(hybrid.native_entries > 0 && hybrid.native_steps > 0);
    CHECK(hybrid.native_steps < hybrid.traced_steps);
  }
}

} // namespace

int main() {
  return test_main([] {
    bridge_and_recovery();
    native_fault_replays_only_private_state();
    native_segments_keep_heap_and_continuations_live();
  });
}
