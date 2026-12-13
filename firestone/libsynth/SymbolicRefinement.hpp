#ifndef FIRESTONE_LIBSYNTH_SYMBOLIC_REFINEMENT_HPP
#define FIRESTONE_LIBSYNTH_SYMBOLIC_REFINEMENT_HPP

// Generic query/transport/witness/replay orchestration. No fixed SMT script,
// object language, solver, model decoder or proof checker is supplied.

#include "common.hpp"

#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace libstone::firestone::synth::symbolic
{

struct Query
{
  std::string script;
  std::vector<std::string> model_names;
};

template <class Candidate, class Witness, class BuildQuery, class Transport,
          class Decode, class Replay>
Check<Witness>
verify (const Candidate &candidate, BuildQuery build_query,
        Transport transport, Decode decode, Replay replay, Budget budget,
        Provenance provenance)
{
  auto meter = make_meter (budget);
  if (!meter.consume (Tick::Step, 1))
    return make_check<Witness> (Verification::Limit, std::nullopt,
                                meter.trace (), Evidence::None,
                                "verification step budget reached");
  const Query query = build_query (candidate);
  if (!meter.consume (Tick::SolverCall, 1))
    return make_check<Witness> (Verification::Limit, std::nullopt,
                                meter.trace (), Evidence::None,
                                "solver-call budget reached");
  const SmtResponse response = transport (
      query.script, std::span<const std::string> (query.model_names.data (),
                                                  query.model_names.size ()));
  const std::string scope = "transport=" + provenance.transport + ";format="
                            + provenance.format + ";logic=" + provenance.logic;

  switch (response.status)
    {
    case SmtStatus::Unsat:
      return make_check<Witness> (Verification::Accepted, std::nullopt,
                                  meter.trace (), Evidence::SolverClaim,
                                  "unsat claim scoped to caller encoding; "
                                      + scope);
    case SmtStatus::Unknown:
      return make_check<Witness> (Verification::Undecided, std::nullopt,
                                  meter.trace (), Evidence::None,
                                  "solver unknown; " + scope);
    case SmtStatus::Unsupported:
      return make_check<Witness> (Verification::Unsupported, std::nullopt,
                                  meter.trace (), Evidence::None,
                                  "solver unsupported; " + scope);
    case SmtStatus::Error:
    case SmtStatus::TransportFailure:
    case SmtStatus::ParseError:
      return make_check<Witness> (Verification::Error, std::nullopt,
                                  meter.trace (), Evidence::None,
                                  "solver response error; " + scope);
    case SmtStatus::Sat:
      break;
    }

  if (!response.model_complete)
    return make_check<Witness> (Verification::Error, std::nullopt,
                                meter.trace (), Evidence::None,
                                "sat response lacks complete raw model");
  auto witness = decode (response);
  if (!witness)
    return make_check<Witness> (Verification::Error, std::nullopt,
                                meter.trace (), Evidence::None,
                                "caller could not decode raw model");
  const auto replay_status = replay (candidate, *witness);
  if (replay_status != Verification::Accepted
      && replay_status != Verification::Refuted)
    return make_check<Witness> (replay_status, std::nullopt, meter.trace (),
                                Evidence::None, "witness replay inconclusive");
  if (replay_status == Verification::Accepted)
    return make_check<Witness> (
        Verification::Undecided, std::nullopt, meter.trace (), Evidence::None,
        "model witness did not replay as a refutation");
  return make_check<Witness> (
      Verification::Refuted, std::optional<Witness>{ std::move (*witness) },
      meter.trace (), Evidence::Bounded,
      "raw model decoded and replayed as a bounded witness");
}

} // namespace libstone::firestone::synth::symbolic
#endif // FIRESTONE_LIBSYNTH_SYMBOLIC_REFINEMENT_HPP
