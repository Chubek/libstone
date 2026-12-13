#ifndef FIRESTONE_LIBSYNTH_PROGRAM_REPAIR_HPP
#define FIRESTONE_LIBSYNTH_PROGRAM_REPAIR_HPP

// Bounded lowest-cost patch selection. Sites, patches, validation, cost and
// candidate identity are caller-owned; the original candidate is never
// changed.

#include "common.hpp"

#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <utility>

namespace libstone::firestone::synth::repair
{

template <class Candidate, class Patch, class Apply, class Validate,
          class Cost, class Hash, class Equal>
Outcome<Candidate>
first (const Candidate &original, std::span<const Patch> patches, Apply apply,
       Validate validate, Cost cost, Budget budget, Hash hash, Equal equal)
{
  auto meter = make_meter (budget);
  CandidateSet<Candidate, Hash, Equal> seen (hash, equal);
  std::optional<Candidate> best;
  std::size_t best_cost = std::numeric_limits<std::size_t>::max ();
  bool undecided = false;
  bool unsupported = false;

  for (const auto &patch : patches)
    {
      if (!meter.consume (Tick::Step, 1))
        break;
      auto patched = apply (original, patch);
      if (!patched)
        continue;
      const auto candidate_cost = cost (*patched);
      if (!meter.consume (Tick::Candidate, candidate_cost))
        break;
      if (!seen.insert (*patched))
        continue;
      const auto verdict = validate (*patched);
      if (verdict == Verification::Accepted
          && (!best || candidate_cost < best_cost))
        {
          best = std::move (*patched);
          best_cost = candidate_cost;
          continue;
        }
      switch (verdict)
        {
        case Verification::Accepted:
          break;
        case Verification::Refuted:
          break;
        case Verification::Undecided:
          undecided = true;
          break;
        case Verification::Unsupported:
          unsupported = true;
          break;
        case Verification::Limit:
          meter.mark (SearchStatus::Limit);
          break;
        case Verification::Error:
          meter.mark (SearchStatus::Error);
          break;
        case Verification::Cancelled:
          meter.mark (SearchStatus::Cancelled);
          break;
        }
      if (meter.status () == SearchStatus::Limit
          || meter.status () == SearchStatus::Error
          || meter.status () == SearchStatus::Cancelled)
        break;
    }

  if (best)
    {
      if (meter.status () != SearchStatus::Exhausted)
        return make_outcome (meter, std::move (best), Evidence::Bounded,
                             "interrupted, best accepted patch so far");
      meter.mark_found ();
      return make_outcome (meter,
                           std::optional<Candidate>{ std::move (*best) },
                           Evidence::Bounded, undecided || unsupported
                               ? "accepted patch with unresolved alternatives"
                               : "lowest-cost accepted patch");
    }
  if (meter.status () == SearchStatus::Exhausted)
    {
      if (unsupported)
        meter.mark (SearchStatus::Unsupported);
      else if (undecided)
        meter.mark (SearchStatus::Unknown);
    }
  return make_empty_outcome<Candidate> (meter, Evidence::None,
                                        meter.status ()
                                                == SearchStatus::Exhausted
                                            ? "finite patch space exhausted"
                                            : "no accepted patch");
}

} // namespace libstone::firestone::synth::repair
#endif // FIRESTONE_LIBSYNTH_PROGRAM_REPAIR_HPP
