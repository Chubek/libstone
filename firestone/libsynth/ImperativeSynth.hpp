#ifndef FIRESTONE_LIBSYNTH_IMPERATIVESYNTH_HPP
#define FIRESTONE_LIBSYNTH_IMPERATIVESYNTH_HPP

#include "common.hpp"
#include <deque>

namespace libstone::firestone::synth::imperative
{
// Breadth-first straight-line synthesis over all initial states simultaneously.
// execute returns an optional successor. A disabled statement rejects that prefix.
// The length bound defines the finite language, including the empty program.
template<class State, class Op, class Execute, class Accept>
Outcome<std::vector<Op>>
synthesize (std::vector<State> initial, const std::vector<Op>& ops,
            std::size_t length, Execute execute, Accept accept, Budget budget)
{
  using Result = std::vector<Op>;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  struct Prefix { Result code; std::vector<State> states; };
  std::deque<Prefix> queue;
  queue.push_back ({ {}, std::move (initial) });
  while (!queue.empty ()) {
    if (!m.consume (Tick::Step)) return stop ("step limit");
    auto p = std::move (queue.front ());
    queue.pop_front ();
    if (!m.consume (Tick::Candidate)) return stop ("candidate limit");
    if (accept (p.states)) {
      return make_outcome (m, std::optional<Result> { std::move (p.code) },
                         Evidence::Bounded, "accepted within supplied domain");
    }
    if (p.code.size () == length) continue;
    for (const auto& op : ops) {
      if (!m.consume (Tick::Work)) return stop ("work limit");
      std::vector<State> next;
      for (const auto& s : p.states) {
        if (!m.consume (Tick::Work)) return stop ("work limit");
        auto after = execute (s, op);
        if (!after) break;
        next.push_back (std::move (*after));
      }
      if (next.size () == p.states.size ()) {
        auto code = p.code;
        code.push_back (op);
        queue.push_back ({ std::move (code), std::move (next) });
      }
    }
  }
  return stop ("no statement sequence within length bound");
}
} // namespace libstone::firestone::synth::imperative
#endif
