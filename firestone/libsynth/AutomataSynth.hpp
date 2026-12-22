#ifndef FIRESTONE_LIBSYNTH_AUTOMATASYNTH_HPP
#define FIRESTONE_LIBSYNTH_AUTOMATASYNTH_HPP

#include "common.hpp"

namespace libstone::firestone::synth::automata
{
// Construct a deterministic prefix tree accepting exactly the positive
// sample language. Missing transitions reject. Conflicting labels are infeasible.
template<class Symbol> struct State {
  std::vector<std::pair<Symbol, std::size_t>> edges;
  std::optional<bool> label;
};

template<class Symbol, class Equal>
Outcome<std::vector<State<Symbol>>>
infer (const std::vector<std::pair<std::vector<Symbol>, bool>>& rows,
       Equal equal, Budget budget)
{
  using Result = std::vector<State<Symbol>>;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  if (!m.consume (Tick::Step)) return stop ("step limit");
  Result states (1);
  for (const auto& [word, label] : rows) {
    if (!m.consume (Tick::Work)) return stop ("work limit");
    std::size_t q = 0;
    for (const auto& x : word) {
      if (!m.consume (Tick::Step)) return stop ("step limit");
      std::size_t dest = states.size ();
      for (const auto& [symbol, to] : states[q].edges) {
        if (!m.consume (Tick::Work)) return stop ("work limit");
        if (equal (symbol, x)) { dest = to; break; }
      }
      if (dest == states.size ()) {
        states[q].edges.emplace_back (x, dest);
        states.emplace_back ();
      }
      q = dest;
    }
    if (states[q].label && *states[q].label != label)
      return stop ("contradictory word labels");
    states[q].label = label;
  }
  if (!m.consume (Tick::Candidate)) return stop ("candidate limit");
  return make_outcome (m, std::optional<Result> { std::move (states) },
                         Evidence::Bounded, "accepted within supplied domain");
}
} // namespace libstone::firestone::synth::automata
#endif
