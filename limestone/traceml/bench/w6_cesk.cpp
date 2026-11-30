#include "cesk_theta.hpp"

#include <array>
#include <chrono>
#include <iomanip>
#include <iostream>

namespace cesk = limestone::traceml::cesk_theta;
using enum cesk::Opcode;

namespace {

constexpr cesk::Cell iterations = 10000;
constexpr size_t guest_steps = 7 * iterations + 5;
constexpr size_t runs = 20, samples = 9, warmups = 3;
const cesk::Program countdown{
    {Lambda, 3}, {Apply1}, {Stop},
    {Load, 0}, {Constant, 1}, {Sub}, {Store, 0}, {Load, 0}, {Test}, {Branch, 3, 10},
    {Load, 0}, {Return},
};

double sample(const cesk::ExecutionOptions& options, size_t count) {
  const std::array input{iterations};
  const auto start = std::chrono::steady_clock::now();
  for (size_t i = 0; i < count; ++i) {
    const auto run = cesk::execute(countdown, input, options);
    if (!run) throw std::runtime_error(run.error().message);
    const auto& result = run.value();
    const bool hot = options.hot_threshold != 0;
    if (result.steps != guest_steps || result.state.stack.size() != 1 ||
        result.state.stack.back() != 0 || (hot ? result.traced_steps == 0 : result.traced_steps != 0))
      throw std::runtime_error("unexpected countdown state or tier");
  }
  const std::chrono::duration<double, std::nano> elapsed = std::chrono::steady_clock::now() - start;
  return elapsed.count() / (count * guest_steps);
}

} // namespace

int main() {
  try {
    cesk::ExecutionOptions cold;
    cold.hot_threshold = 0;
    auto hot = cold;
    hot.hot_threshold = 1;
    sample(cold, warmups);
    sample(hot, warmups);

    const std::array options{cold, hot};
    std::array<std::array<double, samples>, 2> timings{};
    for (size_t trial = 0; trial < samples; ++trial) {
      for (size_t position = 0; position < options.size(); ++position) {
        const size_t tier = (trial + position) % options.size();
        timings[tier][trial] = sample(options[tier], runs);
      }
    }
    const std::array labels{"interpreter", "portable"};
    std::cout << "CESK-Theta countdown: " << iterations << " iterations, " << guest_steps
              << " guest steps/run, " << warmups << " warmup runs/tier, " << samples
              << " alternating samples of " << runs << " runs/tier\n";
    for (size_t tier = 0; tier < labels.size(); ++tier) {
      auto sorted = timings[tier];
      std::ranges::sort(sorted);
      std::cout << labels[tier] << " ns/guest step (median " << std::fixed << std::setprecision(3)
                << sorted[samples / 2] << "):";
      for (const auto timing : timings[tier]) std::cout << ' ' << timing;
      std::cout << '\n';
    }
    return 0;
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
