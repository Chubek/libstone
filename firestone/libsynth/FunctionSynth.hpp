#ifndef FIRESTONE_LIBSYNTH_FUNCTIONSYNTH_HPP
#define FIRESTONE_LIBSYNTH_FUNCTIONSYNTH_HPP

#include "common.hpp"

namespace libstone::firestone::synth::functions
{
// Choose one implementation per function in topological order.
// requires_impl(i, impl) lists (callee, required implementation) pairs.
// The final predicate checks the linked set, including shared callees.
template<class Dependencies, class Accept>
Outcome<std::vector<std::size_t>>
synthesize (const std::vector<std::vector<std::size_t>>& domains,
            Dependencies requires_impl, Accept accept, Budget budget)
{
  using Result = std::vector<std::size_t>;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  std::optional<Result> answer;

  detail::product<std::size_t> (m, domains.size (),
    [&] (std::size_t i) -> const auto& { return domains[i]; },
    [&] (std::span<const std::size_t> choice) {
      if (!m.consume (Tick::Candidate)) return false;
      for (std::size_t i = 0; i < choice.size (); ++i) {
        if (!m.consume (Tick::Work)) return false;
        for (auto [callee, impl] : requires_impl (i, choice[i])) {
          if (!m.consume (Tick::Work)) return false;
          if (callee >= i || choice[callee] != impl) return true;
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
} // namespace libstone::firestone::synth::functions
#endif
