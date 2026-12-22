#ifndef FIRESTONE_LIBSYNTH_COMPONENTSYNTH_HPP
#define FIRESTONE_LIBSYNTH_COMPONENTSYNTH_HPP

#include "common.hpp"

namespace libstone::firestone::synth::components
{
// Typed acyclic wiring for a fixed component sketch. Each port domain
// names available input or output slots. Outputs follow external slots in
// component order. Arity lists input counts. Return flattened source slots.
template<class Compatible, class Accept>
Outcome<std::vector<std::size_t>>
synthesize (std::size_t inputs, const std::vector<std::size_t>& arity,
            const std::vector<std::vector<std::size_t>>& domains,
            Compatible compatible, Accept accept, Budget budget)
{
  using Result = std::vector<std::size_t>;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  std::optional<Result> answer;
  std::size_t ports = 0;
  for (auto n : arity) {
    if (!m.consume (Tick::Work)) return stop ("work limit");
    if (n > domains.size () - ports) {
      m.mark (SearchStatus::Error);
      return stop ("missing port domain");
    }
    ports += n;
  }
  if (ports != domains.size ()) {
    m.mark (SearchStatus::Error);
    return stop ("unused port domain");
  }
  detail::product<std::size_t> (m, domains.size (),
    [&] (std::size_t i) -> const auto& { return domains[i]; },
    [&] (std::span<const std::size_t> choice) {
      if (!m.consume (Tick::Candidate)) return false;
      std::size_t port = 0;
      for (std::size_t i = 0; i < arity.size (); ++i) {
        if (!m.consume (Tick::Work)) return false;
        for (std::size_t j = 0; j < arity[i]; ++j) {
          if (!m.consume (Tick::Work)) return false;
          auto slot = choice[port++];
          if (slot >= inputs && slot - inputs >= i) return true;
          if (!compatible (i, j, slot)) return true;
        }
      }
      if (!accept (choice)) return true;
      answer.emplace (choice.begin (), choice.end ());
      return false;
    });
  if (!answer) return stop ("no solution in supplied domains");
  return make_outcome (m, std::optional<Result> { std::move (*answer) },
                         Evidence::Bounded, "accepted within supplied domain");
}
} // namespace libstone::firestone::synth::components
#endif
