#ifndef FIRESTONE_LIBSYNTH_DEDUCTIVESYNTH_HPP
#define FIRESTONE_LIBSYNTH_DEDUCTIVESYNTH_HPP

#include "common.hpp"

namespace libstone::firestone::synth::deductive
{
// Forward chaining over finite numbered propositions. Each rule derives
// one conclusion from all premises. The returned rule indices form a replayable
// derivation in dependency order. Rule soundness is the caller's obligation.
struct Rule { std::vector<std::size_t> premises; std::size_t conclusion; };

inline Outcome<std::vector<std::size_t>>
derive (const std::vector<std::size_t>& axioms, const std::vector<Rule>& rules,
        std::size_t goal, Budget budget)
{
  using Result = std::vector<std::size_t>;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  std::unordered_set<std::size_t> known;
  for (auto fact : axioms) {
    if (!m.consume (Tick::Work)) return stop ("work limit");
    known.insert (fact);
  }
  Result proof;
  while (!known.contains (goal)) {
    if (!m.consume (Tick::Step)) return stop ("step limit");
    auto old = known.size ();
    for (std::size_t i = 0; i < rules.size (); ++i) {
      if (!m.consume (Tick::Work)) return stop ("work limit");
      const auto& rule = rules[i];
      if (known.contains (rule.conclusion)) continue;
      bool ready = true;
      for (auto premise : rule.premises) {
        if (!m.consume (Tick::Work)) return stop ("work limit");
        if (!known.contains (premise)) { ready = false; break; }
      }
      if (!ready) continue;
      known.insert (rule.conclusion);
      proof.push_back (i);
      if (rule.conclusion == goal) break;
    }
    if (known.size () == old) return stop ("goal absent at fixed point");
  }
  if (!m.consume (Tick::Candidate)) return stop ("candidate limit");
  return make_outcome (m, std::optional<Result> { std::move (proof) },
                         Evidence::Bounded, "accepted within supplied domain");
}
} // namespace libstone::firestone::synth::deductive
#endif
