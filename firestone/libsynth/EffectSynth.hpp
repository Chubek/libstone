#ifndef FIRESTONE_LIBSYNTH_EFFECTSYNTH_HPP
#define FIRESTONE_LIBSYNTH_EFFECTSYNTH_HPP

#include "common.hpp"

namespace libstone::firestone::synth::effects
{
// Minimum-cardinality cover of required effects with no forbidden effects.
// Masks use set semantics. Order and multiplicity are unobservable here.
template<class Mask>
Outcome<std::vector<std::size_t>>
cover (const std::vector<Mask>& effects, Mask required, Mask allowed, Budget budget)
{
  using Result = std::vector<std::size_t>;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  std::vector<std::pair<Mask, Result>> queue {{Mask{}, {}}};
  for (std::size_t i = 0; i < queue.size (); ++i) {
    if (!m.consume (Tick::Step)) return stop ("step limit");
    auto [seen, path] = queue[i];
    if ((seen & required) == required) {
      if (!m.consume (Tick::Candidate)) return stop ("candidate limit");
      return make_outcome (m, std::optional<Result> { std::move (path) },
                         Evidence::Bounded, "accepted within supplied domain");
    }
    for (std::size_t j = path.empty () ? 0 : path.back () + 1;
         j < effects.size (); ++j) {
      if (!m.consume (Tick::Work)) return stop ("work limit");
      Mask next = seen | effects[j];
      if (next == seen || (next & allowed) != next) continue;
      auto extended = path;
      extended.push_back (j);
      queue.emplace_back (next, std::move (extended));
    }
  }
  return stop ("required effects cannot be covered");
}
} // namespace libstone::firestone::synth::effects
#endif
