#ifndef FIRESTONE_LIBSYNTH_SEMANTICPRUNING_HPP
#define FIRESTONE_LIBSYNTH_SEMANTICPRUNING_HPP

#include "common.hpp"
#include <type_traits>

namespace libstone::firestone::synth::pruning
{
// Keep the cheapest representative per observational signature. Equal
// signatures must be substitutable in every remaining context. Rebuild when
// the observation set changes. Stable ties preserve input order.
template<class T, class Signature, class Equal, class Cost>
Outcome<std::vector<T>>
reduce (const std::vector<T>& terms, Signature signature, Equal equal,
        Cost cost, Budget budget)
{
  using Result = std::vector<T>;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  Result representatives;
  using Key = std::decay_t<decltype (signature (terms.front ()))>;
  std::vector<Key> keys;
  for (const auto& term : terms) {
    if (!m.consume (Tick::Step)) return stop ("step limit");
    auto price = cost (term);
    if (!m.consume (Tick::Candidate, price)) return stop ("candidate limit");
    auto key = signature (term);
    std::size_t i = 0;
    for (; i < keys.size (); ++i) {
      if (!m.consume (Tick::Work)) return stop ("work limit");
      if (equal (keys[i], key)) break;
    }
    if (i == keys.size ()) {
      keys.push_back (std::move (key));
      representatives.push_back (term);
    } else if (price < cost (representatives[i])) {
      representatives[i] = term;
    }
  }
  return make_outcome (m, std::optional<Result> { std::move (representatives) },
                         Evidence::Bounded, "accepted within supplied domain");
}
} // namespace libstone::firestone::synth::pruning
#endif
