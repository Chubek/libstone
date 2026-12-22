#ifndef FIRESTONE_LIBSYNTH_MULTIOBJECTIVESEARCH_HPP
#define FIRESTONE_LIBSYNTH_MULTIOBJECTIVESEARCH_HPP

#include "common.hpp"

namespace libstone::firestone::synth::multi_objective
{
// Incremental Pareto frontier, minimizing all dimensions. Objective
// vectors must have equal nonzero length. Retain the first tie only.
template<class T, class Evaluate>
Outcome<std::vector<T>>
frontier (const std::vector<T>& items, Evaluate evaluate, Budget budget)
{
  using Result = std::vector<T>;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  Result front;
  std::vector<std::vector<std::size_t>> scores;
  for (const auto& item : items) {
    if (!m.consume (Tick::Step)) return stop ("step limit");
    if (!m.consume (Tick::Candidate)) return stop ("candidate limit");
    std::vector<std::size_t> score = evaluate (item);
    if (score.empty () || (!scores.empty () && scores.front ().size () != score.size ())) {
      m.mark (SearchStatus::Error);
      return stop ("invalid objective dimensions");
    }
    bool dominated = false;
    for (std::size_t i = 0; i < scores.size (); ) {
      bool better = false, worse = false;
      for (std::size_t k = 0; k < score.size (); ++k) {
        if (!m.consume (Tick::Work)) return stop ("work limit");
        better |= score[k] < scores[i][k];
        worse |= score[k] > scores[i][k];
      }
      if (!better) { dominated = true; break; }
      if (worse) { ++i; continue; }
      if (i + 1 != scores.size ()) {
        scores[i] = std::move (scores.back ());
        front[i] = std::move (front.back ());
      }
      scores.pop_back ();
      front.pop_back ();
    }
    if (!dominated) {
      scores.push_back (std::move (score));
      front.push_back (item);
    }
  }
  return make_outcome (m, std::optional<Result> { std::move (front) },
                         Evidence::Bounded, "accepted within supplied domain");
}
} // namespace libstone::firestone::synth::multi_objective
#endif
