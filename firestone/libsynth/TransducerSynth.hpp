#ifndef FIRESTONE_LIBSYNTH_TRANSDUCERSYNTH_HPP
#define FIRESTONE_LIBSYNTH_TRANSDUCERSYNTH_HPP

#include "common.hpp"

namespace libstone::firestone::synth::transducers
{
// Infer a partial Mealy machine from aligned traces. Each edge consumes
// one input and emits one output. Identical prefixes must agree on emissions.
template<class In, class Out> struct Edge { In input; Out output; std::size_t to; };

template<class In, class Out, class SameInput, class SameOutput>
Outcome<std::vector<std::vector<Edge<In, Out>>>>
infer (const std::vector<std::vector<std::pair<In, Out>>>& traces,
       SameInput same_input, SameOutput same_output, Budget budget)
{
  using Result = std::vector<std::vector<Edge<In, Out>>>;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  if (!m.consume (Tick::Step)) return stop ("step limit");
  Result machine (1);
  for (const auto& trace : traces) {
    if (!m.consume (Tick::Work)) return stop ("work limit");
    std::size_t q = 0;
    for (const auto& [in, out] : trace) {
      if (!m.consume (Tick::Step)) return stop ("step limit");
      auto next = machine.size ();
      for (const auto& edge : machine[q]) {
        if (!m.consume (Tick::Work)) return stop ("work limit");
        if (!same_input (edge.input, in)) continue;
        if (!same_output (edge.output, out))
          return stop ("inconsistent emission for shared prefix");
        next = edge.to;
        break;
      }
      if (next == machine.size ()) {
        machine[q].push_back ({in, out, next});
        machine.emplace_back ();
      }
      q = next;
    }
  }
  if (!m.consume (Tick::Candidate)) return stop ("candidate limit");
  return make_outcome (m, std::optional<Result> { std::move (machine) },
                         Evidence::Bounded, "accepted within supplied domain");
}
} // namespace libstone::firestone::synth::transducers
#endif
