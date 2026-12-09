#ifndef FIRESTONE_LIBSYNTH_REFINEMENT_CALC_HPP
#define FIRESTONE_LIBSYNTH_REFINEMENT_CALC_HPP

// Finite-state refinement checks and Cartesian-product construction. Validity
// never extends beyond the states supplied by the caller.

#include "common.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace libstone::firestone::synth::refine
{

template <class State, class Candidate, class CheckRow>
Check<State>
verify (std::span<const State> states, const Candidate &candidate,
        CheckRow check, Budget budget)
{
  auto meter = make_meter (budget);
  bool undecided = false;
  bool unsupported = false;
  for (const auto &state : states)
    {
      if (!meter.consume (Tick::Step, 1))
        return make_check<State> (Verification::Limit, std::nullopt,
                                  meter.trace (), Evidence::None,
                                  "finite-state budget reached");
      const auto verdict = check (candidate, state);
      switch (verdict)
        {
        case Verification::Accepted:
          continue;
        case Verification::Refuted:
          return make_check<State> (
              Verification::Refuted, std::optional<State>{ state },
              meter.trace (), Evidence::Bounded, "state refuted candidate");
        case Verification::Undecided:
          undecided = true;
          continue;
        case Verification::Unsupported:
          unsupported = true;
          continue;
        case Verification::Limit:
          return make_check<State> (Verification::Limit, std::nullopt,
                                    meter.trace (), Evidence::None,
                                    "row checker reported limit");
        case Verification::Error:
          return make_check<State> (Verification::Error, std::nullopt,
                                    meter.trace (), Evidence::None,
                                    "row checker reported error");
        case Verification::Cancelled:
          return make_check<State> (Verification::Cancelled, std::nullopt,
                                    meter.trace (), Evidence::None,
                                    "row checker reported cancellation");
        }
    }
  if (unsupported)
    return make_check<State> (Verification::Unsupported, std::nullopt,
                              meter.trace (), Evidence::None,
                              "at least one row unsupported");
  if (undecided)
    return make_check<State> (Verification::Undecided, std::nullopt,
                              meter.trace (), Evidence::None,
                              "at least one row undecided");
  return make_check<State> (Verification::Accepted, std::nullopt,
                            meter.trace (), Evidence::Bounded,
                            "supplied finite states accepted");
}

template <class Row, class Value, class MakeRow>
Outcome<std::vector<Row>>
cartesian (std::span<const std::vector<Value>> domains, MakeRow make_row,
           Budget budget)
{
  auto meter = make_meter (budget);
  std::vector<Row> rows;
  std::vector<Value> chosen;

  auto product = [&] (auto &&self, std::size_t index) -> bool
    {
      if (!meter.consume (Tick::Step, 1))
        return false;
      if (index == domains.size ())
        {
          if (!meter.consume (Tick::Work, 1))
            return false;
          if (!meter.consume (Tick::Candidate, 1))
            return false;
          rows.push_back (make_row (
              std::span<const Value> (chosen.data (), chosen.size ())));
          return true;
        }
      if (domains[index].empty ())
        return true;
      for (const auto &value : domains[index])
        {
          chosen.push_back (value);
          const bool ok = self (self, index + 1);
          chosen.pop_back ();
          if (!ok)
            return false;
        }
      return true;
    };

  const bool complete = product (product, 0);
  return Outcome<std::vector<Row>>{
    meter.status (), std::optional<std::vector<Row>>{ std::move (rows) },
    meter.trace (), Evidence::Bounded,
    complete ? "finite Cartesian product completed"
             : "Cartesian product stopped at explicit budget"
  };
}

} // namespace libstone::firestone::synth::refine
#endif // FIRESTONE_LIBSYNTH_REFINEMENT_CALC_HPP
