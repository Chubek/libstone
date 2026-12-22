#ifndef FIRESTONE_LIBSYNTH_SYMBOLICEXECUTION_HPP
#define FIRESTONE_LIBSYNTH_SYMBOLICEXECUTION_HPP

#include "common.hpp"
#include <deque>

namespace libstone::firestone::synth::execution
{
// Explore symbolic states breadth first. Each state includes its path
// condition. expand returns successors with branch assumptions incorporated.
// feasible classifies the full path, including the initial state. Only Unsat
// prunes conclusively. Sat paths still need concrete replay before use as witnesses.
template<class State, class Expand, class Terminal, class Feasible>
Outcome<std::vector<State>>
explore (State initial, Expand expand, Terminal terminal,
         Feasible feasible, Budget budget)
{
  using Result = std::vector<State>;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  Result exits;
  std::deque<State> pending;
  pending.push_back (std::move (initial));
  bool unknown = false, unsupported = false;
  while (!pending.empty ()) {
    if (!m.consume (Tick::Step)) return stop ("step limit");
    auto state = std::move (pending.front ());
    pending.pop_front ();
    if (!m.consume (Tick::SolverCall)) return stop ("solver limit");
    auto status = feasible (state);
    if (!m.consume (Tick::Work, 0)) return stop ("deadline");
    switch (status) {
      case SmtStatus::Unsat: continue;
      case SmtStatus::Unknown: unknown = true; continue;
      case SmtStatus::Unsupported: unsupported = true; continue;
      case SmtStatus::Sat: break;
      default:
        m.mark (SearchStatus::Error);
        return stop ("path solver failed");
    }
    if (terminal (state)) {
      if (!m.consume (Tick::Candidate)) return stop ("candidate limit");
      exits.push_back (std::move (state));
    } else {
      for (auto&& next : expand (state)) {
        if (!m.consume (Tick::Work)) return stop ("work limit");
        pending.push_back (next);
      }
    }
  }
  if (unknown || unsupported) {
    m.mark (unsupported ? SearchStatus::Unsupported : SearchStatus::Unknown);
    return stop ("unresolved symbolic paths");
  }
  if (exits.empty ()) return stop ("no feasible terminal path");
  return make_outcome (m, std::optional<Result> {std::move (exits)},
                       Evidence::SolverClaim, "terminal path conditions satisfiable");
}
} // namespace libstone::firestone::synth::execution
#endif
