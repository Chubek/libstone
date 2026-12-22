#ifndef FIRESTONE_LIBSYNTH_LOOPSYNTH_HPP
#define FIRESTONE_LIBSYNTH_LOOPSYNTH_HPP

#include "common.hpp"

namespace libstone::firestone::synth::loops
{
// Find a guard/body pair with a strictly decreasing natural-valued rank.
// Check the postcondition against the initial and final states on every row.
// A missing successor is an invalid execution.
struct Loop { std::size_t guard, body; };

template<class State, class Guard, class Step, class Rank, class Post>
Outcome<Loop>
synthesize (const std::vector<State>& inputs, std::size_t guards,
            std::size_t bodies, Guard guard, Step step, Rank rank,
            Post post, Budget budget)
{
  using Result = Loop;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  for (std::size_t g = 0; g < guards; ++g)
    for (std::size_t b = 0; b < bodies; ++b) {
      if (!m.consume (Tick::Step)) return stop ("step limit");
      if (!m.consume (Tick::Candidate)) return stop ("candidate limit");
      bool valid = true;
      for (const auto& input : inputs) {
        if (!m.consume (Tick::Work)) return stop ("work limit");
        State s = input;
        while (guard (g, s)) {
          if (!m.consume (Tick::Work)) return stop ("work limit");
          auto next = step (b, s);
          if (!next || !(rank (*next) < rank (s))) {
            valid = false;
            break;
          }
          s = std::move (*next);
        }
        if (!valid || !post (input, s)) { valid = false; break; }
      }
      if (valid) {
        return make_outcome (m, std::optional<Result> { Loop {g, b} },
                         Evidence::Bounded, "accepted within supplied domain");
      }
    }
  return stop ("no ranked loop fits inputs");
}
} // namespace libstone::firestone::synth::loops
#endif
