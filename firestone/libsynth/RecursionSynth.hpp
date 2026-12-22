#ifndef FIRESTONE_LIBSYNTH_RECURSIONSYNTH_HPP
#define FIRESTONE_LIBSYNTH_RECURSIONSYNTH_HPP

#include "common.hpp"

namespace libstone::firestone::synth::recursion
{
// Synthesize a primitive recursion from a base value and a step rule.
// step(rule, n, f(n-1)) computes f(n). Missing expected rows are unconstrained.
// The result holds the base and rule indices.
template<class T, class Step, class Equal>
Outcome<std::vector<std::size_t>>
synthesize (const std::vector<T>& bases, std::size_t rules,
            const std::vector<std::optional<T>>& expected, Step step, Equal equal, Budget budget)
{
  using Result = std::vector<std::size_t>;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  std::optional<Result> answer;
  const std::size_t counts[] = {bases.size (), rules};
  std::vector<std::vector<std::size_t>> domains;
  for (auto count : counts) {
    if (!m.consume (Tick::Work)) return stop ("work limit");
    domains.emplace_back ();
    for (std::size_t i = 0; i < count; ++i) {
      if (!m.consume (Tick::Work)) return stop ("work limit");
      domains.back ().push_back (i);
    }
  }
  detail::product<std::size_t> (m, domains.size (),
    [&] (std::size_t i) -> const auto& { return domains[i]; },
    [&] (std::span<const std::size_t> choice) {
      if (!m.consume (Tick::Candidate)) return false;
      T value = bases[choice[0]];
      for (std::size_t n = 0; n < expected.size (); ++n) {
        if (!m.consume (Tick::Work)) return false;
        if (n) value = step (choice[1], n, value);
        if (expected[n] && !equal (value, *expected[n])) return true;
      }
      answer.emplace (choice.begin (), choice.end ());
      return false;
    });
  if (!answer) return stop ("no solution in supplied domains");
  return make_outcome (m, std::optional<Result> { std::move (*answer) },
                         Evidence::Bounded, "accepted within supplied domain");
}
} // namespace libstone::firestone::synth::recursion
#endif
