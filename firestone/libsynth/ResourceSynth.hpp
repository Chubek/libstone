#ifndef FIRESTONE_LIBSYNTH_RESOURCESYNTH_HPP
#define FIRESTONE_LIBSYNTH_RESOURCESYNTH_HPP

#include "common.hpp"

namespace libstone::firestone::synth::resources
{
// Shortest ownership plan over bit sets. Uses borrow live resources.
// Consume removes owned bits, acquire creates fresh bits. An action can
// replace a consumed resource atomically. Exact final ownership prevents leaks.
template<class Mask> struct Action { Mask use, consume, acquire; };

template<class State>
Outcome<std::vector<std::size_t>>
plan (State initial, State target, const std::vector<Action<State>>& actions,
      Budget budget)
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
    if (state == target) {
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
      const auto& a = actions[j];
      State needed = a.use | a.consume;
      if ((state & needed) != needed) continue;
      State left = state ^ a.consume;
      if ((left & a.acquire) != State{}) continue;
      State next = left | a.acquire;
      bool seen = false;
      for (const auto& item : queue) {
        if (!m.consume (Tick::Work)) return stop ("work limit");
        if (item.state == next) { seen = true; break; }
      }
      if (!seen) queue.push_back ({next, i, j});
    }
  }
  return stop ("goal unreachable");
}
} // namespace libstone::firestone::synth::resources
#endif
