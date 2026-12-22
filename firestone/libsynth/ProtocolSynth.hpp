#ifndef FIRESTONE_LIBSYNTH_PROTOCOLSYNTH_HPP
#define FIRESTONE_LIBSYNTH_PROTOCOLSYNTH_HPP

#include "common.hpp"

namespace libstone::firestone::synth::protocols
{
// Shortest legal event trace to a goal, with caller-defined state identity.
// advance(state, event) returns an optional state. Missing means disabled.
// Identity must preserve goal membership and all future transitions.
template<class State, class Event, class Advance, class Goal, class Equal>
Outcome<std::vector<std::size_t>>
plan (State initial, const std::vector<Event>& actions,
      Advance advance, Goal goal, Equal equal, Budget budget)
{
  using Result = std::vector<std::size_t>;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  struct Node { State state; std::size_t parent, action; };
  std::vector<Node> queue {{std::move (initial), 0, 0}};
  for (std::size_t i = 0; i < queue.size (); ++i) {
    if (!m.consume (Tick::Step)) return stop ("step limit");
    const auto state = queue[i].state;
    if (goal (state)) {
      if (!m.consume (Tick::Candidate)) return stop ("candidate limit");
      Result path;
      for (auto k = i; k; k = queue[k].parent) {
        if (!m.consume (Tick::Work)) return stop ("work limit");
        path.push_back (queue[k].action);
      }
      std::reverse (path.begin (), path.end ());
      return make_outcome (m, std::optional<Result> { std::move (path) },
                         Evidence::Bounded, "accepted within supplied domain");
    }
    for (std::size_t j = 0; j < actions.size (); ++j) {
      if (!m.consume (Tick::Work)) return stop ("work limit");
      auto next = advance (state, actions[j]);
      if (!next) continue;
      bool seen = false;
      for (const auto& item : queue) {
        if (!m.consume (Tick::Work)) return stop ("work limit");
        if (equal (item.state, *next)) { seen = true; break; }
      }
      if (!seen) queue.push_back ({std::move (*next), i, j});
    }
  }
  return stop ("goal unreachable");
}
} // namespace libstone::firestone::synth::protocols
#endif
