#ifndef FIRESTONE_LIBSYNTH_ABSTRACTINTERPRETATION_HPP
#define FIRESTONE_LIBSYNTH_ABSTRACTINTERPRETATION_HPP

#include "common.hpp"
#include <deque>

namespace libstone::firestone::synth::abstract_domain
{
// Forward worklist with an explicit unreachable bottom. successors(i)
// enumerates destination indices. transfer(i,j,state) returns an optional image.
// merge(j,old,image) performs join or widening and must overapproximate both.
// Convergence and soundness depend on the caller's abstract domain.
template<class State, class Successors, class Transfer, class Merge, class Equal>
Outcome<std::vector<std::optional<State>>>
analyze (std::size_t nodes, std::size_t entry, State initial,
         Successors successors, Transfer transfer, Merge merge, Equal equal,
         Budget budget)
{
  using Result = std::vector<std::optional<State>>;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  if (entry >= nodes) {
    m.mark (SearchStatus::Error);
    return stop ("invalid entry");
  }
  if (!m.consume (Tick::Work, nodes)) return stop ("node limit");
  Result states (nodes);
  states[entry] = std::move (initial);
  std::deque<std::size_t> pending {entry};
  std::vector<bool> queued (nodes);
  queued[entry] = true;
  while (!pending.empty ()) {
    if (!m.consume (Tick::Step)) return stop ("step limit");
    auto i = pending.front ();
    pending.pop_front ();
    queued[i] = false;
    for (std::size_t j : successors (i)) {
      if (!m.consume (Tick::Work)) return stop ("work limit");
      if (j >= nodes) {
        m.mark (SearchStatus::Error);
        return stop ("invalid successor");
      }
      auto image = transfer (i, j, *states[i]);
      if (!image) continue;
      if (states[j]) {
        auto joined = merge (j, *states[j], *image);
        if (equal (*states[j], joined)) continue;
        states[j] = std::move (joined);
      } else states[j] = std::move (*image);
      if (!queued[j]) {
        pending.push_back (j);
        queued[j] = true;
      }
    }
  }
  if (!m.consume (Tick::Candidate)) return stop ("candidate limit");
  return make_outcome (m, std::optional<Result> { std::move (states) },
                         Evidence::Bounded, "accepted within supplied domain");
}
} // namespace libstone::firestone::synth::abstract_domain
#endif
