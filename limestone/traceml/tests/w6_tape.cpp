#include "cesk_theta.hpp"
#include "../../tests/test.hpp"

#include <array>
#include <bit>
#include <random>

namespace cesk = limestone::traceml::cesk_theta;
using enum cesk::Opcode;

namespace {

constexpr uint64_t seed = 0x56f2846cb50a7d41;

void compare_tape(std::mt19937_64& random) {
  const auto iterations = 8 + random() % 57;
  const auto initial = random();
  const auto operation_count = 1 + random() % 8;
  constexpr std::array operations{Add, Sub, Mul};
  cesk::Program tape{{Lambda, 3}, {Apply2}, {Stop}};
  for (size_t op = 0; op < operation_count; ++op) {
    const auto opcode = operations[random() % operations.size()];
    const auto operand = std::bit_cast<cesk::Cell>(random());
    tape.insert(tape.end(), {{Load, 1}, {Constant, operand}, {opcode}, {Store, 1}});
  }
  tape.insert(tape.end(), {{Load, 1}, {Print}, {Load, 0}, {Constant, 1},
                          {Sub}, {Store, 0}, {Load, 0}, {Test}});
  const auto branch_pc = tape.size();
  tape.insert(tape.end(), {{Branch, 3, static_cast<cesk::Cell>(branch_pc + 1)}, {Load, 1}, {Return}});

  // CESK wraps i64 arithmetic; the oracle uses unsigned arithmetic explicitly.
  uint64_t wrapped = initial;
  for (size_t i = 0; i < iterations; ++i) {
    for (size_t pc = 3; pc < 3 + 4 * operation_count; pc += 4) {
      const auto operand = std::bit_cast<uint64_t>(tape[pc + 1].operand);
      switch (tape[pc + 2].opcode) {
        case Add: wrapped += operand; break;
        case Sub: wrapped -= operand; break;
        case Mul: wrapped *= operand; break;
        default: throw std::logic_error("unexpected generated opcode");
      }
    }
  }
  const auto expected = std::bit_cast<cesk::Cell>(wrapped);
  const std::array input{static_cast<cesk::Cell>(iterations), std::bit_cast<cesk::Cell>(initial)};

  cesk::ExecutionOptions cold;
  cold.hot_threshold = 0;
  auto hot = cold;
  hot.hot_threshold = 1 + random() % 4;
  hot.max_trace_length = branch_pc - 2; // The trace has exactly this many instructions.
  size_t polls = 0;
  hot.cancelled = [&] { ++polls; return false; };
  const auto plain = take(cesk::execute(tape, input, cold));
  const auto traced = take(cesk::execute(tape, input, hot));
  CHECK(plain.state == traced.state);
  CHECK(traced.state.output == expected);
  CHECK(traced.state.stack == std::vector<cesk::Cell>{expected});
  CHECK(traced.state.store == std::vector<cesk::Cell>({0, expected}));
  CHECK(traced.steps == 5 + iterations * (branch_pc - 2));
  CHECK(polls == traced.steps && plain.steps == traced.steps);
  CHECK(traced.steps == traced.interpreted_steps + traced.traced_steps);
  CHECK(plain.traced_steps == 0 && plain.traces.empty() && plain.side_exits.empty());
  CHECK(traced.traced_steps > 0 && traced.completed_trace_iterations > 0);
  CHECK(traced.side_exits.size() == 1);
  const auto& exit = traced.side_exits.front();
  CHECK(exit.resume_pc == branch_pc && exit.steps == traced.steps - 4);
  CHECK(exit.guard == cesk::Guard{cesk::GuardKind::Branch, 1} && exit.actual == 0);

  hot.step_limit = cold.step_limit = traced.steps - 1 - random() % (branch_pc - 2);
  polls = 0;
  const auto hot_error = cesk::execute(tape, input, hot);
  const auto cold_error = cesk::execute(tape, input, cold);
  fails(hot_error, limestone::Error::Code::ResourceLimit);
  fails(cold_error, limestone::Error::Code::ResourceLimit);
  CHECK(hot_error.error().message == cold_error.error().message);
  CHECK(polls == hot.step_limit);
}

} // namespace

int main() {
  return test_main([] {
    std::mt19937_64 random(seed);
    for (size_t index = 0; index < 128; ++index) {
      try {
        compare_tape(random);
      } catch (const std::exception& error) {
        throw std::runtime_error("seed 0x56f2846cb50a7d41, tape " + std::to_string(index) +
                                 ": " + error.what());
      }
    }
  });
}
