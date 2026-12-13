#ifndef FIRESTONE_LIBSYNTH_CEGIS_HPP
#define FIRESTONE_LIBSYNTH_CEGIS_HPP

// A bounded counterexample-guided loop. Candidate generation, verification,
// witness meaning and both identity relations are caller-owned.

#include "common.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace libstone::firestone::synth::cegis
{

template <class Counterexample> struct OracleAnswer
{
  Verification status;
  std::optional<Counterexample> witness;
  std::string diagnostic;
};

template <class Candidate, class Counterexample, class Generate, class Oracle,
          class Hash, class Equal, class CexHash, class CexEqual>
Outcome<Candidate>
solve (Generate generate, Oracle oracle, Budget budget, Hash hash, Equal equal,
       CexHash cex_hash, CexEqual cex_equal)
{
  auto meter = make_meter (budget);
  CandidateSet<Candidate, Hash, Equal> seen_candidates (hash, equal);
  CandidateSet<Counterexample, CexHash, CexEqual> seen_counterexamples (
      cex_hash, cex_equal);
  std::vector<Counterexample> counterexamples;
  bool undecided = false;
  bool unsupported = false;
  bool stop = false;

  while (!stop)
    {
      if (!meter.consume (Tick::Step, 1))
        break;
      auto candidates = generate (std::span<const Counterexample> (
          counterexamples.data (), counterexamples.size ()));
      if (!meter.consume (Tick::Work, candidates.size ()))
        break;
      bool refined = false;
      for (auto &candidate : candidates)
        {
          if (seen_candidates.contains (candidate))
            continue;
          if (!meter.consume (Tick::Candidate, 1))
            {
              stop = true;
              break;
            }
          seen_candidates.insert (candidate);
          if (!meter.consume (Tick::SolverCall, 1))
            {
              stop = true;
              break;
            }
          const auto answer = oracle (candidate);
          if (!meter.consume (Tick::Work, 0))
            break;
          switch (answer.status)
            {
            case Verification::Accepted:
              meter.mark_found ();
              return make_outcome (
                  meter, std::optional<Candidate>{ std::move (candidate) },
                  Evidence::Bounded, answer.diagnostic.empty ()
                      ? "oracle accepted candidate" : answer.diagnostic);
            case Verification::Refuted:
              if (!answer.witness)
                {
                  meter.mark (SearchStatus::Error);
                  return make_empty_outcome<Candidate> (
                      meter, Evidence::None, "oracle refuted without witness");
                }
              if (seen_counterexamples.insert (*answer.witness))
                {
                  counterexamples.push_back (*answer.witness);
                  refined = true;
                }
              break;
            case Verification::Undecided:
              undecided = true;
              break;
            case Verification::Unsupported:
              unsupported = true;
              break;
            case Verification::Limit:
              meter.mark (SearchStatus::Limit);
              stop = true;
              break;
            case Verification::Error:
              meter.mark (SearchStatus::Error);
              stop = true;
              break;
            case Verification::Cancelled:
              meter.mark (SearchStatus::Cancelled);
              stop = true;
              break;
            }
          if (stop)
            return make_empty_outcome<Candidate> (
                meter, Evidence::None, answer.diagnostic.empty ()
                    ? "oracle stopped search" : answer.diagnostic);
          if (refined)
            break;
        }
      if (stop || !refined)
        break;
    }

  if (meter.status () == SearchStatus::Exhausted)
    {
      if (unsupported)
        meter.mark (SearchStatus::Unsupported);
      else if (undecided)
        meter.mark (SearchStatus::Unknown);
    }
  return make_empty_outcome<Candidate> (
      meter, Evidence::None,
      meter.status () == SearchStatus::Exhausted
          ? "generator batch exhausted without refinement"
          : "CEGIS stopped without an accepted candidate");
}

} // namespace libstone::firestone::synth::cegis
#endif // FIRESTONE_LIBSYNTH_CEGIS_HPP
