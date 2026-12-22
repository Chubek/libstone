#ifndef FIRESTONE_LIBSYNTH_SEQUENCESYNTH_HPP
#define FIRESTONE_LIBSYNTH_SEQUENCESYNTH_HPP

#include "common.hpp"

namespace libstone::firestone::synth::sequences
{
// Synthesize a fused filter/map/left-fold from examples. Each policy receives
// its index first. initial is copied per row. No intermediate sequence is stored.
struct Pipeline { std::size_t filter, map, fold; };

template<class X, class Y, class Keep, class Map, class Fold, class Equal>
Outcome<Pipeline>
infer (const std::vector<std::pair<std::vector<X>, Y>>& rows, Y initial,
       std::size_t filters, std::size_t maps, std::size_t folds,
       Keep keep, Map map, Fold fold, Equal equal, Budget budget)
{
  using Result = Pipeline;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  for (std::size_t f = 0; f < filters; ++f) {
    if (!m.consume (Tick::Step)) return stop ("step limit");
    for (std::size_t g = 0; g < maps; ++g) {
      if (!m.consume (Tick::Step)) return stop ("step limit");
      for (std::size_t h = 0; h < folds; ++h) {
        if (!m.consume (Tick::Candidate)) return stop ("candidate limit");
        bool valid = true;
        for (const auto& [xs, expected] : rows) {
          if (!m.consume (Tick::Work)) return stop ("work limit");
          auto value = initial;
          for (const auto& x : xs) {
            if (!m.consume (Tick::Work)) return stop ("work limit");
            if (keep (f, x)) value = fold (h, value, map (g, x));
          }
          if (!equal (value, expected)) { valid = false; break; }
        }
        if (valid) {
          return make_outcome (m, std::optional<Result> { Pipeline {f, g, h} },
                         Evidence::Bounded, "accepted within supplied domain");
        }
      }
    }
  }
  return stop ("no matching pipeline");
}
} // namespace libstone::firestone::synth::sequences
#endif
