#ifndef FIRESTONE_LIBSYNTH_INVARIANTSYNTH_HPP
#define FIRESTONE_LIBSYNTH_INVARIANTSYNTH_HPP

#include "common.hpp"

namespace libstone::firestone::synth::invariants
{
// Houdini elimination over positive states and implication samples.
// Return the strongest surviving conjunction excluding every negative state.
// An empty conjunction is true. Inductiveness is relative to supplied edges.
template<class State, class Holds>
Outcome<std::vector<std::size_t>>
infer (std::size_t predicates, const std::vector<State>& positive,
       const std::vector<State>& negative,
       const std::vector<std::pair<State, State>>& edges,
       Holds holds, Budget budget)
{
  using Result = std::vector<std::size_t>;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  Result live;
  for (std::size_t p = 0; p < predicates; ++p) {
    if (!m.consume (Tick::Candidate)) return stop ("candidate limit");
    live.push_back (p);
  }
  auto weaken = [&] (const State& s) {
    std::size_t n = 0;
    for (auto p : live) {
      if (!m.consume (Tick::Work)) return false;
      if (holds (p, s)) live[n++] = p;
    }
    live.resize (n);
    return true;
  };
  auto satisfies = [&] (const State& s) {
    for (auto p : live)
      if (!m.consume (Tick::Work) || !holds (p, s)) return false;
    return true;
  };
  for (const auto& s : positive) {
    if (!m.consume (Tick::Work)) return stop ("work limit");
    if (!weaken (s)) return stop ("initial state limit");
  }
  std::size_t old;
  do {
    if (!m.consume (Tick::Step)) return stop ("step limit");
    old = live.size ();
    for (const auto& [from, to] : edges) {
      if (!m.consume (Tick::Work)) return stop ("work limit");
      if (satisfies (from) && !weaken (to)) return stop ("edge limit");
      if (m.status () == SearchStatus::Limit) return stop ("edge limit");
    }
  } while (old != live.size ());
  for (const auto& s : negative) {
    if (!m.consume (Tick::Work)) return stop ("work limit");
    if (satisfies (s)) return stop ("negative state cannot be excluded");
    if (m.status () == SearchStatus::Limit) return stop ("negative check limit");
  }
  return make_outcome (m, std::optional<Result> { std::move (live) },
                         Evidence::Bounded, "accepted within supplied domain");
}
} // namespace libstone::firestone::synth::invariants
#endif
