#include "cesk_theta.hpp"
#include "../../tests/test.hpp"

#include <array>
#include <limits>

using namespace limestone;
namespace cesk = traceml::cesk_theta;
using enum cesk::Opcode;
using Kind = cesk::MachineState::ValueKind;
using cesk::Cell;
using cesk::SuspendReason;

namespace {

void dynamic_storage() {
  // Each closure captures the previous environment and its application adds a
  // new cell. A deep lexical load distinguishes growth from mere stack use.
  cesk::Program chain;
  constexpr size_t depth = 300;
  for (size_t index = 0; index < depth; ++index) {
    chain.push_back({Constant, static_cast<Cell>(index)});
    chain.push_back({Lambda, static_cast<Cell>(chain.size() + 2)});
    chain.push_back({Apply1});
  }
  chain.insert(chain.end(), {{Load, static_cast<Cell>(depth - 1)}, {Stop}});
  fails(cesk::verify(chain), Error::Code::InvalidArgument);
  take(cesk::verify_extended(chain, 0));
  cesk::ExecutionOptions options;
  options.limits = {0, 0, 0, 0, 0, 0};
  auto result = take(cesk::execute(chain, {}, options));
  CHECK(result.state.stack == std::vector<Cell>{0});
  CHECK(result.state.closures.size() == depth && result.state.store.size() == depth);
  CHECK(result.state.environment.size() == depth && result.state.continuations.size() == depth);
  for (auto slot : {&cesk::ExecutionOptions::Limits::store, &cesk::ExecutionOptions::Limits::closures,
                    &cesk::ExecutionOptions::Limits::continuations}) {
    auto limited = options;
    limited.limits.*slot = depth - 1;
    fails(cesk::execute(chain, {}, limited), Error::Code::ResourceLimit);
  }
  chain[chain.size() - 2].operand = 0; // legal lexical index; runtime capture breaches the limit
  options.limits.environment = depth - 1;
  fails(cesk::execute(chain, {}, options), Error::Code::ResourceLimit);

  std::vector<Cell> input(600);
  fails(cesk::execute({{Stop}}, input), Error::Code::ResourceLimit);
  options.limits.stack = 601;
  CHECK(take(cesk::execute({{Constant, 42}, {Stop}}, input, options)).state.stack.back() == 42);
  options.limits.stack = 600;
  fails(cesk::execute({{Constant, 42}, {Stop}}, input, options), Error::Code::ResourceLimit);
  options.limits.heap = 1;
  fails(cesk::execute({{MakeTuple, 0}, {MakeTuple, 0}, {Stop}}, {}, options), Error::Code::ResourceLimit);
}

void checkpoint_ownership() {
  cesk::ExecutionOptions options;
  options.suspend_after_steps = 4;
  options.typed_closures = true;
  auto suspended = [&] {
    cesk::Program code{{Constant, 41}, {Lambda, 4}, {Apply1}, {Stop},
      {Load, 0}, {Suspend, static_cast<Cell>(SuspendReason::ForeignCall)}, {Constant, 1}, {Add}, {Return}};
    auto result = take(cesk::execute(code, {}, options));
    CHECK(result.suspended == SuspendReason::Budget && result.steps == 4 && result.state.pc == 5);
    CHECK(result.state.stack == std::vector<Cell>{41} && result.state.continuations.size() == 1);
    code.assign(1, {Stop});
    return result;
  }();
  suspended.state = {}; // public observation state is independent of immutable checkpoint
  auto host_exit = take(cesk::resume(suspended));
  CHECK(host_exit.suspended == SuspendReason::ForeignCall && host_exit.steps == 1 && host_exit.state.pc == 6);
  for (int retry = 0; retry < 2; ++retry) {
    auto completed = take(cesk::resume(host_exit));
    CHECK(!completed.suspended && !completed.checkpoint && completed.steps == 4);
    CHECK(completed.state.stack == std::vector<Cell>{42} && completed.state.continuations.empty());
    CHECK(completed.state.typed_closures);
    fails(cesk::resume(completed), Error::Code::InvalidArgument);
  }
  auto too_small = options;
  too_small.limits.stack = 1;
  fails(cesk::resume(host_exit, too_small), Error::Code::ResourceLimit);

  auto cancel = cesk::ExecutionOptions{};
  cancel.suspend_on_cancellation = true;
  size_t polls = 0;
  cancel.cancelled = [&] { return ++polls == 2; };
  auto interrupted = take(cesk::execute({{Constant, 42}, {Stop}}, {}, cancel));
  CHECK(interrupted.suspended == SuspendReason::Cancellation && interrupted.steps == 1 && polls == 2);
  CHECK(take(cesk::resume(interrupted)).state.stack == std::vector<Cell>{42});
}

void observer_commit_order() {
  const cesk::Program countdown{{Constant, 8}, {Lambda, 3}, {Apply1}, {Load, 0}, {Constant, 1},
    {Sub}, {Store, 0}, {Load, 0}, {Test}, {Branch, 3, 10}, {Stop}};
  std::vector<cesk::TraceStep> observed[2];
  size_t traced = 0, cancelled_polls = 0;
  for (size_t tier = 0; tier < 2; ++tier) {
    cesk::ExecutionOptions options;
    options.hot_threshold = tier;
    options.cancelled = [&] { ++cancelled_polls; return false; };
    options.step_observer = [&](const cesk::StepObservation& event) {
      CHECK(event.state && event.state->pc == event.successor);
      CHECK(event.instruction == countdown[event.pc]);
      if (event.traced) ++traced;
      observed[tier].push_back({event.pc, event.successor, event.instruction, event.guard});
    };
    const auto result = take(cesk::execute(countdown, {}, options));
    CHECK(observed[tier].size() == result.steps);
    CHECK(cancelled_polls == result.steps * (tier + 1));
    if (tier) CHECK(result.side_exits.size() == 1 && result.traced_steps == traced && traced > 0);
  }
  CHECK(observed[0] == observed[1]);
  cesk::ExecutionOptions options;
  options.step_observer = [](const auto&) { throw Error{Error::Code::Timeout, "host failure"}; };
  fails(cesk::execute({{Stop}}, {}, options), Error::Code::Internal);
}

void typed_values() {
  constexpr Cell low = std::numeric_limits<Cell>::min(), high = std::numeric_limits<Cell>::max();
  const cesk::Program code{{Constant, low}, {MakeVariant, high}, {MakeRecord, 1}, {MakeTuple, 1},
    {TupleGet, 0}, {RecordGet, 0}, {VariantValue}, {Stop}};
  CHECK(take(cesk::execute(code)).state.stack == std::vector<Cell>{low});
  CHECK(take(cesk::execute({{Constant, 1}, {MakeVariant, high}, {VariantTag}, {Stop}}))
        .state.stack == std::vector<Cell>{high});
  for (Cell fake : std::array<Cell, 3>{low, -1, 0}) {
    fails(cesk::execute({{MakeTuple, 0}, {Constant, fake}, {TupleGet, 0}, {Stop}}), Error::Code::InvalidArgument);
  }
  fails(cesk::execute({{MakeTuple, 0}, {RecordGet, 0}, {Stop}}), Error::Code::InvalidArgument);
  fails(cesk::execute({{MakeTuple, 0}, {Neg}, {Stop}}), Error::Code::InvalidArgument);
  CHECK(take(cesk::execute({{MakeTuple, 0}, {Constant, 0}, {Eq}, {Stop}})).state.stack == std::vector<Cell>{0});

  cesk::ExecutionOptions typed;
  typed.typed_closures = true;
  const cesk::Program fake_closure{{Lambda, 5}, {Drop}, {Constant, 0}, {Apply0}, {Stop},
    {Constant, 42}, {Return}};
  CHECK(take(cesk::execute(fake_closure)).state.stack == std::vector<Cell>{42});
  fails(cesk::execute(fake_closure, {}, typed), Error::Code::InvalidArgument);

  // Captured and returned references preserve provenance through store cells.
  const cesk::Program captures{{Constant, 42}, {MakeTuple, 1}, {Lambda, 6},
    {Apply1}, {TupleGet, 0}, {Stop}, {Load, 0}, {Return}};
  CHECK(take(cesk::execute(captures, {}, typed)).state.stack == std::vector<Cell>{42});
  fails(cesk::execute({{Constant, high}, {Constant, 1}, {CheckedAdd}, {Stop}}), Error::Code::InvalidArgument);
  fails(cesk::execute({{Constant, low}, {CheckedNeg}, {Stop}}), Error::Code::InvalidArgument);
  fails(cesk::execute({{Constant, low}, {Constant, -1}, {Mod}, {Stop}}), Error::Code::InvalidArgument);
  fails(cesk::execute({{Constant, 1}, {Constant, 64}, {Shl}, {Stop}}), Error::Code::InvalidArgument);
  CHECK(take(cesk::execute({{Constant, low}, {Constant, 63}, {Shr}, {Stop}})).state.stack == std::vector<Cell>{-1});
}

void foreign_and_exceptions() {
  cesk::ExecutionOptions options;
  options.hot_threshold = 1;
  size_t calls = 0;
  options.foreigns.push_back({"increment", 1, false, true,
    [&](std::span<const Cell> args, const cesk::MachineState& state) {
      ++calls;
      CHECK(state.pc == 3 && args.size() == 1);
      return Result<Cell>::ok(args[0] - 1);
    }});
  const cesk::Program code{{Constant, 5}, {Lambda, 10}, {Apply1},
    {CallForeign}, {Store, 0}, {Load, 0}, {Test}, {Branch, 10, 8}, {Load, 0}, {Stop},
    {Load, 0}, {Jump, 3}};
  fails(cesk::verify_extended(code, 0), Error::Code::InvalidArgument);
  take(cesk::verify_extended(code, 1));
  auto result = take(cesk::execute(code, {}, options));
  CHECK(result.state.stack == std::vector<Cell>{0});
  CHECK(result.traced_steps == 0 && result.abandoned_recordings > 0 && calls == 5);
  auto no_room = options;
  no_room.foreigns[0].arity = 0;
  no_room.limits.stack = 1;
  fails(cesk::execute({{Constant, 0}, {CallForeign}, {Stop}}, {}, no_room), Error::Code::ResourceLimit);
  CHECK(calls == 5);
  fails(cesk::execute({{MakeTuple, 0}, {CallForeign}, {Stop}}, {}, options), Error::Code::InvalidArgument);
  CHECK(calls == 5);

  options.foreigns[0].apply = [](auto, const auto&) -> Result<Cell> {
    throw cesk::ExecutionOptions::GuestThrow{42};
  };
  fails(cesk::execute(code, {}, options), Error::Code::Internal);
  options.foreigns[0].may_throw = true;
  auto raised = take(cesk::execute(code, {}, options));
  CHECK(raised.suspended == SuspendReason::GuestException && raised.state.exception == 42);
  CHECK(!raised.checkpoint && raised.state.pc == 4 && raised.state.stack.empty());
  raised = take(cesk::execute({{MakeTuple, 0}, {Throw}, {Stop}}));
  CHECK(raised.suspended == SuspendReason::GuestException && raised.state.exception_kind == Kind::Heap);
  CHECK(!raised.checkpoint && raised.state.exception == 0);
}

void collection_and_tail_calls() {
  cesk::MachineState legacy;
  fails(cesk::collect(legacy), Error::Code::Unsupported);
  cesk::ExecutionOptions options;
  options.typed_closures = true;
  options.collect_on_pressure = true;
  options.limits.store = 4;
  options.limits.continuations = 1;
  options.limits.heap = 1;
  const cesk::Program tail{{Constant, 500}, {Constant, 0}, {Lambda, 5}, {Apply2}, {Stop},
    {Lambda, 10}, {Store, 1}, {Load, 0}, {Load, 1}, {TailApply1},
    {Load, 0}, {Test}, {Branch, 13, 19}, {Load, 0}, {Constant, 1}, {Sub}, {Load, 2},
    {TailApply1}, {Stop}, {Load, 0}, {Return}};
  auto result = take(cesk::execute(tail, {}, options));
  CHECK(result.state.stack == std::vector<Cell>{0} && result.state.continuations.empty());
  CHECK(result.collections > 0 && result.reclaimed_cells > 0);
  fails(cesk::execute({{Lambda, 2}, {TailApply0}, {Stop}}, {}, options), Error::Code::InvalidArgument);
  auto aggregate = take(cesk::execute({{MakeTuple, 0}, {Drop}, {Constant, 42}, {MakeTuple, 1},
    {TupleGet, 0}, {Stop}}, {}, options));
  CHECK(aggregate.reclaimed_cells == 1 && aggregate.state.stack == std::vector<Cell>{42});
  // The self-referential closure/environment is unreachable after return.
  CHECK(take(cesk::collect(result.state)) > 0 && result.state.closures.empty() && result.state.store.empty());
  CHECK(result.state.stack == std::vector<Cell>{0});

  options.collect_on_pressure = false;
  options.limits.heap = 0;
  auto printed = take(cesk::execute({{MakeTuple, 0}, {Drop}, {Constant, 42}, {MakeTuple, 1}, {Print}, {Stop}},
    {}, options));
  CHECK(printed.state.output == 1 && printed.state.output_kind == Kind::Heap);
  CHECK(take(cesk::collect(printed.state)) == 1);
  CHECK(printed.state.output == 0 && printed.state.heap[0].fields == std::vector<Cell>{42});
}

} // namespace

int main() {
  return test_main([] {
    dynamic_storage();
    checkpoint_ownership();
    observer_commit_order();
    typed_values();
    foreign_and_exceptions();
    collection_and_tail_calls();
  });
}
