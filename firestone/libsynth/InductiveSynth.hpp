#ifndef FIRESTONE_LIBSYNTH_INDUCTIVE_SYNTH_HPP
#define FIRESTONE_LIBSYNTH_INDUCTIVE_SYNTH_HPP

// Bounded validation against supplied observations. The caller's `agrees`
// callback owns all evaluation and may report Undecided or Unsupported.

#include "common.hpp"

#include <optional>
#include <span>
#include <utility>

namespace libstone::firestone::synth::induction
{

template <class Candidate, class Example, class Agrees>
Check<Candidate>
validate (const Candidate &candidate, std::span<const Example> examples,
          Agrees agrees, Budget budget)
{
  auto meter = make_meter (budget);
  bool undecided = false;
  bool unsupported = false;
  for (const auto &example : examples)
    {
      if (!meter.consume (Tick::Step, 1))
        return make_check<Candidate> (Verification::Limit, std::nullopt,
                                      meter.trace (), Evidence::None,
                                      "validation step budget reached");
      const auto verdict = agrees (candidate, example);
      switch (verdict)
        {
        case Verification::Accepted:
          continue;
        case Verification::Refuted:
          return make_check<Candidate> (Verification::Refuted,
                                        std::optional<Candidate>{ candidate },
                                        meter.trace (), Evidence::Bounded,
                                        "observation refuted candidate");
        case Verification::Undecided:
          undecided = true;
          continue;
        case Verification::Unsupported:
          unsupported = true;
          continue;
        case Verification::Limit:
          return make_check<Candidate> (Verification::Limit, std::nullopt,
                                        meter.trace (), Evidence::None,
                                        "validator reported limit");
        case Verification::Error:
          return make_check<Candidate> (Verification::Error, std::nullopt,
                                        meter.trace (), Evidence::None,
                                        "validator reported error");
        case Verification::Cancelled:
          return make_check<Candidate> (Verification::Cancelled, std::nullopt,
                                        meter.trace (), Evidence::None,
                                        "validator reported cancellation");
        }
    }
  if (unsupported)
    return make_check<Candidate> (Verification::Unsupported, std::nullopt,
                                  meter.trace (), Evidence::None,
                                  "observation unsupported");
  if (undecided)
    return make_check<Candidate> (Verification::Undecided, std::nullopt,
                                  meter.trace (), Evidence::None,
                                  "at least one observation undecided");
  return make_check<Candidate> (
      Verification::Accepted, std::optional<Candidate>{ candidate },
      meter.trace (), Evidence::Bounded, "bounded observations accepted");
}

template <class Candidate, class Example, class Agrees>
Outcome<Candidate>
find (std::span<const Candidate> candidates, std::span<const Example> examples,
      Agrees agrees, Budget budget)
{
  auto meter = make_meter (budget);
  bool undecided = false;
  bool unsupported = false;
  for (const auto &candidate : candidates)
    {
      if (!meter.consume (Tick::Candidate, 1))
        return make_empty_outcome<Candidate> (meter, Evidence::None,
                                              "candidate budget reached");
      bool refuted = false;
      bool uncertain = false;
      bool unhandled = false;
      for (const auto &example : examples)
        {
          if (!meter.consume (Tick::Step, 1))
            return make_empty_outcome<Candidate> (
                meter, Evidence::None, "validation step budget reached");
          const auto verdict = agrees (candidate, example);
          if (verdict == Verification::Accepted)
            continue;
          switch (verdict)
            {
            case Verification::Refuted:
              refuted = true;
              break;
            case Verification::Undecided:
              uncertain = true;
              continue;
            case Verification::Unsupported:
              unhandled = true;
              continue;
            case Verification::Limit:
              meter.mark (SearchStatus::Limit);
              break;
            case Verification::Error:
              meter.mark (SearchStatus::Error);
              break;
            case Verification::Cancelled:
              meter.mark (SearchStatus::Cancelled);
              break;
            case Verification::Accepted:
              break;
            }
          if (meter.status () == SearchStatus::Limit
              || meter.status () == SearchStatus::Error
              || meter.status () == SearchStatus::Cancelled)
            return make_empty_outcome<Candidate> (meter, Evidence::None,
                                                  "validator stopped search");
          break;
        }
      if (refuted)
        continue;
      unsupported |= unhandled;
      undecided |= uncertain;
      if (!unhandled && !uncertain)
        {
          meter.mark_found ();
          return make_outcome (meter, std::optional<Candidate>{ candidate },
                               Evidence::Bounded,
                               "bounded observations accepted");
        }
    }
  if (unsupported)
    meter.mark (SearchStatus::Unsupported);
  else if (undecided)
    meter.mark (SearchStatus::Unknown);
  return make_empty_outcome<Candidate> (meter, Evidence::None,
                                        meter.status ()
                                                == SearchStatus::Exhausted
                                            ? "finite candidates exhausted"
                                            : "no bounded candidate accepted");
}

} // namespace libstone::firestone::synth::induction
#endif // FIRESTONE_LIBSYNTH_INDUCTIVE_SYNTH_HPP
