#ifndef FIRESTONE_LIBSYNTH_TYPE_DIRECTED_SYNTHESIS_HPP
#define FIRESTONE_LIBSYNTH_TYPE_DIRECTED_SYNTHESIS_HPP

// Bounded expansion of caller-defined goals. The library does not interpret a
// goal, invent step costs, evaluate candidates or choose an identity relation.

#include "common.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace libstone::firestone::synth::goal
{

template <class Goal, class Candidate> struct Step
{
  Goal goal;
  std::optional<Candidate> result;
  std::size_t cost;
};

template <class Goal, class Candidate, class Expand, class Accept,
          class GoalHash, class GoalEqual, class CandidateHash,
          class CandidateEqual>
Outcome<Candidate>
solve (Goal initial, Expand expand, Accept accept, Budget budget,
       GoalHash goal_hash, GoalEqual goal_equal, CandidateHash candidate_hash,
       CandidateEqual candidate_equal)
{
  auto meter = make_meter (budget);
  CandidateSet<Goal, GoalHash, GoalEqual> seen_goals (goal_hash, goal_equal);
  CandidateSet<Candidate, CandidateHash, CandidateEqual> seen_candidates (
      candidate_hash, candidate_equal);
  std::vector<Step<Goal, Candidate>> frontier;
  frontier.push_back (
      Step<Goal, Candidate>{ std::move (initial), std::nullopt, 0 });

  while (!frontier.empty ())
    {
      std::stable_sort (frontier.begin (), frontier.end (),
                        [] (const auto &a, const auto &b)
                          { return a.cost < b.cost; });
      if (!meter.consume (Tick::Step, 1))
        return make_empty_outcome<Candidate> (meter, Evidence::None,
                                              "goal step budget reached");
      Step<Goal, Candidate> step = std::move (frontier.front ());
      frontier.erase (frontier.begin ());
      if (!meter.consume (Tick::Candidate, step.cost))
        return make_empty_outcome<Candidate> (meter, Evidence::None,
                                              "goal cost budget reached");
      if (step.result && seen_candidates.insert (*step.result)
          && accept (*step.result))
        {
          meter.mark_found ();
          return make_outcome (
              meter, std::optional<Candidate>{ std::move (*step.result) },
              Evidence::Bounded, "goal produced accepted candidate");
        }
      if (!seen_goals.insert (step.goal))
        continue;
      auto successors = expand (step.goal);
      if (!meter.consume (Tick::Work, successors.size ()))
        return make_empty_outcome<Candidate> (meter, Evidence::None,
                                              "goal work budget reached");
      for (auto &successor : successors)
        {
          if (!meter.consume (Tick::Candidate, successor.cost))
            return make_empty_outcome<Candidate> (meter, Evidence::None,
                                                  "goal cost budget reached");
          frontier.push_back (std::move (successor));
        }
    }
  return make_empty_outcome<Candidate> (meter, Evidence::None,
                                        "finite goal space exhausted");
}

} // namespace libstone::firestone::synth::goal
#endif // FIRESTONE_LIBSYNTH_TYPE_DIRECTED_SYNTHESIS_HPP
