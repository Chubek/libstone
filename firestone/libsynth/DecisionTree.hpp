#ifndef FIRESTONE_LIBSYNTH_DECISION_TREE_HPP
#define FIRESTONE_LIBSYNTH_DECISION_TREE_HPP

// Bounded induction over caller-owned predicates and leaves. A learned tree is
// a candidate, not a semantic proof.

#include "common.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace libstone::firestone::synth::tree
{

template <class Candidate, class Example, class Predicate, class Leaf,
          class Holds, class Agrees, class LeafCandidate, class Branch,
          class Cost, class Hash, class Equal>
Outcome<Candidate>
induce (std::span<const Example> rows, std::span<const Predicate> predicates,
        std::span<const Leaf> leaves, Holds holds, Agrees agrees,
        LeafCandidate leaf_candidate, Branch branch, Cost cost, Budget budget,
        Hash hash, Equal equal)
{
  auto meter = make_meter (budget);
  CandidateSet<Candidate, Hash, Equal> seen (hash, equal);

  auto build = [&] (auto &&self, const std::vector<std::size_t> &active,
                    std::vector<bool> used) -> std::optional<Candidate>
    {
      if (!meter.consume (Tick::Step, 1))
        return std::nullopt;
      for (const auto &leaf : leaves)
        {
          bool consistent = true;
          for (const auto index : active)
            {
              if (!meter.consume (Tick::Work))
                return std::nullopt;
              if (!agrees (leaf, rows[index]))
                {
                  consistent = false;
                  break;
                }
            }
          if (!consistent)
            continue;
          Candidate candidate = leaf_candidate (leaf);
          if (!meter.consume (Tick::Candidate, cost (candidate)))
            return std::nullopt;
          // Leaves are structural ingredients and may be reused in different
          // branches; equal branches can also be reused.
          return candidate;
        }
      for (std::size_t p = 0; p < predicates.size (); ++p)
        {
          if (used[p])
            continue;
          if (!meter.consume (Tick::Work, active.size ()))
            return std::nullopt;
          std::vector<std::size_t> yes, no;
          for (const auto index : active)
            {
              if (holds (predicates[p], rows[index]))
                yes.push_back (index);
              else
                no.push_back (index);
            }
          if (yes.empty () || no.empty ())
            continue;
          std::vector<bool> next_used = used;
          next_used[p] = true;
          auto left = self (self, yes, next_used);
          if (!left)
            return std::nullopt;
          auto right = self (self, no, next_used);
          if (!right)
            return std::nullopt;
          Candidate candidate = branch (predicates[p], *left, *right);
          if (!meter.consume (Tick::Candidate, cost (candidate)))
            return std::nullopt;
          return seen.intern (candidate);
        }
      return std::nullopt;
    };

  std::vector<std::size_t> active;
  active.reserve (rows.size ());
  for (std::size_t i = 0; i < rows.size (); ++i)
    active.push_back (i);
  auto result
      = build (build, active, std::vector<bool> (predicates.size (), false));
  if (!result)
    return make_empty_outcome<Candidate> (
        meter, Evidence::None,
        meter.status () == SearchStatus::Limit
            ? "tree budget reached"
            : "no tree within supplied pieces");
  meter.mark_found ();
  return make_outcome (meter, std::optional<Candidate>{ std::move (*result) },
                       Evidence::Bounded, "bounded tree induced");
}

} // namespace libstone::firestone::synth::tree
#endif // FIRESTONE_LIBSYNTH_DECISION_TREE_HPP
