#ifndef FIRESTONE_LIBSYNTH_BOTTOM_UP_ENUMERATION_HPP
#define FIRESTONE_LIBSYNTH_BOTTOM_UP_ENUMERATION_HPP

// Cost-ordered bounded frontier search. There is no built-in grammar,
// evaluator, cost model, identity relation or renderer.

#include "common.hpp"

#include <map>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace libstone::firestone::synth::enumeration
{

template <class Candidate, class Cost, class Expand, class Accept, class Hash,
          class Equal>
Outcome<Candidate>
first (std::span<const Candidate> seeds, Cost cost, Expand expand,
       Accept accept, Budget budget, Hash hash, Equal equal)
{
  auto meter = make_meter (budget);
  CandidateSet<Candidate, Hash, Equal> seen (hash, equal);
  std::multimap<std::size_t, Candidate> frontier;

  for (const auto &seed : seeds)
    {
      if (!seen.insert (seed))
        continue;
      const std::size_t priority = cost (seed);
      if (!meter.consume (Tick::Candidate, priority))
        return make_empty_outcome<Candidate> (meter, Evidence::None,
                                              "seed candidate budget reached");
      frontier.emplace (priority, seed);
    }

  while (!frontier.empty ())
    {
      if (!meter.consume (Tick::Step, 1))
        return make_empty_outcome<Candidate> (
            meter, Evidence::None, "enumeration step budget reached");
      auto node = frontier.extract (frontier.begin ());
      Candidate current = std::move (node.mapped ());
      if (accept (current))
        {
          meter.mark_found ();
          return make_outcome (meter,
                               std::optional<Candidate>{ std::move (current) },
                               Evidence::Bounded, "candidate accepted");
        }
      auto successors = expand (current);
      if (!meter.consume (Tick::Work, successors.size ()))
        return make_empty_outcome<Candidate> (
            meter, Evidence::None, "enumeration work budget reached");
      for (auto &successor : successors)
        {
          if (!seen.insert (successor))
            continue;
          const std::size_t priority = cost (successor);
          if (!meter.consume (Tick::Candidate, priority))
            return make_empty_outcome<Candidate> (meter, Evidence::None,
                                                  "candidate budget reached");
          frontier.emplace (priority, std::move (successor));
        }
    }
  return make_empty_outcome<Candidate> (meter, Evidence::None,
                                        "finite frontier exhausted");
}

template <class Candidate, class Cost, class Expand, class Hash, class Equal>
Outcome<std::vector<Candidate>>
collect (std::span<const Candidate> seeds, Cost cost, Expand expand,
         Budget budget, Hash hash, Equal equal)
{
  auto meter = make_meter (budget);
  CandidateSet<Candidate, Hash, Equal> seen (hash, equal);
  std::multimap<std::size_t, Candidate> frontier;
  std::vector<Candidate> collected;

  for (const auto &seed : seeds)
    {
      if (!seen.insert (seed))
        continue;
      const std::size_t priority = cost (seed);
      if (!meter.consume (Tick::Candidate, priority))
        return Outcome<std::vector<Candidate>>{
          meter.status (),
          std::optional<std::vector<Candidate>>{ std::move (collected) },
          meter.trace (), Evidence::Bounded, "seed candidate budget reached"
        };
      frontier.emplace (priority, seed);
    }

  while (!frontier.empty ())
    {
      if (!meter.consume (Tick::Step, 1))
        return Outcome<std::vector<Candidate>>{
          meter.status (),
          std::optional<std::vector<Candidate>>{ std::move (collected) },
          meter.trace (), Evidence::Bounded, "enumeration step budget reached"
        };
      auto node = frontier.extract (frontier.begin ());
      Candidate current = std::move (node.mapped ());
      collected.push_back (current);
      auto successors = expand (current);
      if (!meter.consume (Tick::Work, successors.size ()))
        return Outcome<std::vector<Candidate>>{
          meter.status (),
          std::optional<std::vector<Candidate>>{ std::move (collected) },
          meter.trace (), Evidence::Bounded, "enumeration work budget reached"
        };
      for (auto &successor : successors)
        {
          if (!seen.insert (successor))
            continue;
          const std::size_t priority = cost (successor);
          if (!meter.consume (Tick::Candidate, priority))
            return Outcome<std::vector<Candidate>>{
              meter.status (),
              std::optional<std::vector<Candidate>>{ std::move (collected) },
              meter.trace (), Evidence::Bounded, "candidate budget reached"
            };
          frontier.emplace (priority, std::move (successor));
        }
    }
  return Outcome<std::vector<Candidate>>{
    meter.status (),
    std::optional<std::vector<Candidate>>{ std::move (collected) },
    meter.trace (), Evidence::Bounded, "finite frontier exhausted"
  };
}

} // namespace libstone::firestone::synth::enumeration
#endif // FIRESTONE_LIBSYNTH_BOTTOM_UP_ENUMERATION_HPP
