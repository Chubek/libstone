#ifndef FIRESTONE_LIBSYNTH_ALGORITHMSELECTION_HPP
#define FIRESTONE_LIBSYNTH_ALGORITHMSELECTION_HPP

#include "common.hpp"

namespace libstone::firestone::synth::algorithms
{
// Minimax selection across workload scenarios. A missing score means the
// algorithm is inapplicable. Ties favor the earliest feasible algorithm.
template<class Algorithm, class Scenario, class Score>
Outcome<Algorithm>
select (const std::vector<Algorithm>& algorithms,
        const std::vector<Scenario>& scenarios, Score score, Budget budget)
{
  using Result = Algorithm;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  std::optional<Result> best;
  std::size_t bound = 0;
  for (const auto& algorithm : algorithms) {
    if (!m.consume (Tick::Step)) return stop ("step limit");
    if (!m.consume (Tick::Candidate)) return stop ("candidate limit");
    bool valid = true;
    std::size_t worst = 0;
    for (const auto& s : scenarios) {
      if (!m.consume (Tick::Work)) return stop ("work limit");
      std::optional<std::size_t> value = score (algorithm, s);
      if (!value) { valid = false; break; }
      worst = std::max (worst, *value);
      if (best && worst >= bound) { valid = false; break; }
    }
    if (valid) { best = algorithm; bound = worst; }
  }
  if (!best) return stop ("no universally applicable algorithm");
  return make_outcome (m, std::optional<Result> { std::move (*best) },
                         Evidence::Bounded, "accepted within supplied domain");
}
} // namespace libstone::firestone::synth::algorithms
#endif
