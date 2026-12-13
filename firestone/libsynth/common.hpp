#ifndef FIRESTONE_LIBSYNTH_COMMON_HPP
#define FIRESTONE_LIBSYNTH_COMMON_HPP

// This header is the only shared vocabulary in LibSynth. It deliberately has
// no expression language, no evaluator, no renderer and no solver. A caller
// supplies the object language, its identity/cost functions, its semantics,
// its transport and every target-language representation.

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace libstone::firestone::synth
{

enum class SearchStatus
{
  Found,
  Exhausted,
  Limit,
  Unknown,
  Unsupported,
  Error,
  Cancelled
};

enum class Verification
{
  Accepted,
  Refuted,
  Undecided,
  Unsupported,
  Limit,
  Error,
  Cancelled
};

enum class SmtStatus
{
  Sat,
  Unsat,
  Unknown,
  Unsupported,
  Error,
  TransportFailure,
  ParseError
};

enum class SynthesisReply
{
  Solution,
  ClaimedInfeasible,
  Fail,
  Unknown,
  Unsupported,
  ParseError,
  TransportFailure
};

enum class CheckStatus
{
  Checked,
  Rejected,
  Unsupported,
  Unknown,
  Limit,
  Error
};

// Evidence describes what a result actually establishes. A bounded check, a
// solver claim, a checked certificate and a trusted assumption are different
// claims; callers must not collapse them into a single Boolean "verified".
enum class Evidence
{
  None,
  Bounded,
  SolverClaim,
  CheckedCertificate,
  TrustedAssumption
};

enum class Tick
{
  Step,
  Candidate,
  Work,
  SolverCall
};

using ClockPoint = std::chrono::steady_clock::time_point;

// Budgets are always explicit. Zero is a real budget (no work), not a request
// for an implicit library default. max_cost is measured in caller-defined
// units; some algorithms charge unit cost.
struct Budget
{
  std::size_t max_steps;
  std::size_t max_candidates;
  std::size_t max_cost;
  std::size_t max_work;
  std::size_t max_solver_calls;
  std::optional<ClockPoint> deadline;

  constexpr Budget (std::size_t steps, std::size_t candidates,
                    std::size_t cost, std::size_t work,
                    std::size_t solver_calls,
                    std::optional<ClockPoint> until = std::nullopt) noexcept
      : max_steps (steps), max_candidates (candidates), max_cost (cost),
        max_work (work), max_solver_calls (solver_calls), deadline (until)
  {
  }

  static constexpr Budget
  bounded (std::size_t steps, std::size_t candidates, std::size_t cost,
           std::size_t work, std::size_t solver_calls) noexcept
  {
    return Budget (steps, candidates, cost, work, solver_calls);
  }

  static Budget
  until (ClockPoint until, std::size_t steps, std::size_t candidates,
         std::size_t cost, std::size_t work, std::size_t solver_calls) noexcept
  {
    return Budget (steps, candidates, cost, work, solver_calls, until);
  }
};

struct Trace
{
  std::size_t steps = 0;
  std::size_t candidates = 0;
  std::size_t peak_cost = 0;
  std::size_t work = 0;
  std::size_t solver_calls = 0;
  bool deadline_hit = false;
};

struct SteadyClock
{
  ClockPoint
  operator() () const noexcept
  {
    return std::chrono::steady_clock::now ();
  }
};

// A clock is injected so tests and hosts can control time without hidden
// global state. consume() is the only accounting primitive; a denied tick
// records Limit and leaves the meter in that state.
template <class Clock> class Meter
{
  Budget budget_;
  Clock clock_;
  Trace trace_;
  SearchStatus status_ = SearchStatus::Exhausted;

  bool
  limit () noexcept
  {
    status_ = SearchStatus::Limit;
    return false;
  }
  bool
  fits (std::size_t current, std::size_t amount,
        std::size_t cap) const noexcept
  {
    return amount <= cap - std::min (current, cap);
  }

public:
  Meter (Budget budget, Clock clock)
      : budget_ (budget), clock_ (std::move (clock))
  {
  }

  bool
  consume (Tick tick, std::size_t amount = 1)
  {
    if (status_ == SearchStatus::Limit || status_ == SearchStatus::Error
        || status_ == SearchStatus::Cancelled)
      return false;
    if (budget_.deadline && clock_ () >= *budget_.deadline)
      {
        trace_.deadline_hit = true;
        return limit ();
      }
    switch (tick)
      {
      case Tick::Step:
        if (!fits (trace_.steps, amount, budget_.max_steps))
          return limit ();
        trace_.steps += amount;
        return true;
      case Tick::Candidate:
        if (trace_.candidates >= budget_.max_candidates
            || amount > budget_.max_cost)
          return limit ();
        ++trace_.candidates;
        trace_.peak_cost = std::max (trace_.peak_cost, amount);
        return true;
      case Tick::Work:
        if (!fits (trace_.work, amount, budget_.max_work))
          return limit ();
        trace_.work += amount;
        return true;
      case Tick::SolverCall:
        if (!fits (trace_.solver_calls, amount, budget_.max_solver_calls))
          return limit ();
        trace_.solver_calls += amount;
        return true;
      }
    return limit ();
  }

  void
  mark (SearchStatus status) noexcept
  {
    if (status_ != SearchStatus::Limit && status_ != SearchStatus::Error
        && status_ != SearchStatus::Cancelled)
      status_ = status;
  }
  void
  mark_found () noexcept
  {
    mark (SearchStatus::Found);
  }
  SearchStatus
  status () const noexcept
  {
    return status_;
  }
  const Trace &
  trace () const noexcept
  {
    return trace_;
  }
  const Budget &
  budget () const noexcept
  {
    return budget_;
  }
};

template <class Clock>
Meter<Clock>
make_meter (Budget budget, Clock clock)
{
  return Meter<Clock> (budget, std::move (clock));
}
inline Meter<SteadyClock>
make_meter (Budget budget)
{
  return Meter<SteadyClock> (budget, SteadyClock{});
}

namespace detail
{
// Iterative prefix traversal preserves the step counts of a recursive
// traversal, including one visit for the empty tuple of zero domains.
template <class Value, class Clock, class Domain, class Emit>
bool
product (Meter<Clock> &meter, std::size_t arity, Domain domain, Emit emit)
{
  std::vector<std::size_t> next;
  std::vector<Value> chosen;
  for (;;)
    {
      if (!meter.consume (Tick::Step))
        return false;
      if (chosen.size () == arity)
        {
          if (!meter.consume (Tick::Work)
              || !emit (std::span<const Value> (chosen)))
            return false;
          if (!chosen.empty ())
            chosen.pop_back ();
        }
      else
        next.push_back (0);

      while (!next.empty ())
        {
          const auto &items = domain (next.size () - 1);
          if (next.back () < items.size ())
            {
              chosen.push_back (items[next.back ()++]);
              break;
            }
          next.pop_back ();
          if (!chosen.empty ())
            chosen.pop_back ();
        }
      if (next.empty ())
        return true;
    }
}
} // namespace detail

template <class T> struct Outcome
{
  SearchStatus status = SearchStatus::Unknown;
  std::optional<T> candidate;
  Trace trace;
  Evidence evidence = Evidence::None;
  std::string diagnostic;
};

template <class Witness> struct Check
{
  Verification status = Verification::Undecided;
  std::optional<Witness> witness;
  Trace trace;
  Evidence evidence = Evidence::None;
  std::string diagnostic;
};

template <class T, class Clock>
Outcome<T>
make_outcome (const Meter<Clock> &meter, std::optional<T> candidate,
              Evidence evidence, std::string diagnostic)
{
  auto status = meter.status ();
  if (candidate && status == SearchStatus::Exhausted)
    status = SearchStatus::Found;
  if (!candidate && status == SearchStatus::Found)
    status = SearchStatus::Error;
  return Outcome<T>{ status, std::move (candidate), meter.trace (), evidence,
                     std::move (diagnostic) };
}

template <class T, class Clock>
Outcome<T>
make_empty_outcome (const Meter<Clock> &meter, Evidence evidence,
                    std::string diagnostic)
{
  return Outcome<T>{ meter.status (), std::nullopt, meter.trace (), evidence,
                     std::move (diagnostic) };
}

template <class Witness>
Check<Witness>
make_check (Verification status, std::optional<Witness> witness, Trace trace,
            Evidence evidence, std::string diagnostic)
{
  return Check<Witness>{ status, std::move (witness), std::move (trace),
                         evidence, std::move (diagnostic) };
}

struct Provenance
{
  std::string format;
  std::string format_version;
  std::string logic;
  std::string feature_set;
  std::string options;
  std::string transport;
  std::string solver;
  std::string request_id;
  std::string bounds;
};

struct SmtBinding
{
  std::string name;
  std::string raw_value;
};

// A response envelope carries raw wire material only. Decoding model values,
// proofs and candidate terms is the caller's responsibility.
struct SmtResponse
{
  SmtStatus status = SmtStatus::Unknown;
  std::vector<SmtBinding> model;
  bool model_complete = false;
  std::string regular;
  std::string diagnostic;
  std::string reason_unknown;
  Provenance provenance;
};

inline SmtResponse
make_smt_response (SmtStatus status, std::string regular,
                   std::string diagnostic, Provenance provenance)
{
  return SmtResponse{ status,
                      {},
                      false,
                      std::move (regular),
                      std::move (diagnostic),
                      {},
                      std::move (provenance) };
}

struct Certificate
{
  std::string format;
  std::string checker;
  std::string claim;
  std::string payload;
  std::vector<std::string> assumptions;
};

inline Certificate
make_certificate (std::string format, std::string checker, std::string claim,
                  std::string payload, std::vector<std::string> assumptions)
{
  return Certificate{ std::move (format), std::move (checker),
                      std::move (claim), std::move (payload),
                      std::move (assumptions) };
}

// There is no default hash or equality policy. Header utilities that
// deduplicate candidates require the caller's identity relation explicitly.
template <class T, class Hash, class Equal> class CandidateSet
{
  std::unordered_set<T, Hash, Equal> values_;

public:
  CandidateSet (Hash hash, Equal equal)
      : values_ (0, std::move (hash), std::move (equal))
  {
  }
  bool
  insert (const T &value)
  {
    return values_.insert (value).second;
  }
  const T &
  intern (const T &value)
  {
    return *values_.insert (value).first;
  }
  bool
  contains (const T &value) const
  {
    return values_.find (value) != values_.end ();
  }
  std::size_t
  size () const noexcept
  {
    return values_.size ();
  }
  const std::unordered_set<T, Hash, Equal> &
  values () const noexcept
  {
    return values_;
  }
};

inline constexpr std::string_view
status_name (SearchStatus status) noexcept
{
  switch (status)
    {
    case SearchStatus::Found:
      return "found";
    case SearchStatus::Exhausted:
      return "exhausted";
    case SearchStatus::Limit:
      return "limit";
    case SearchStatus::Unknown:
      return "unknown";
    case SearchStatus::Unsupported:
      return "unsupported";
    case SearchStatus::Error:
      return "error";
    case SearchStatus::Cancelled:
      return "cancelled";
    }
  return "invalid";
}
inline constexpr std::string_view
status_name (Verification status) noexcept
{
  switch (status)
    {
    case Verification::Accepted:
      return "accepted";
    case Verification::Refuted:
      return "refuted";
    case Verification::Undecided:
      return "undecided";
    case Verification::Unsupported:
      return "unsupported";
    case Verification::Limit:
      return "limit";
    case Verification::Error:
      return "error";
    case Verification::Cancelled:
      return "cancelled";
    }
  return "invalid";
}
inline constexpr std::string_view
status_name (SmtStatus status) noexcept
{
  switch (status)
    {
    case SmtStatus::Sat:
      return "sat";
    case SmtStatus::Unsat:
      return "unsat";
    case SmtStatus::Unknown:
      return "unknown";
    case SmtStatus::Unsupported:
      return "unsupported";
    case SmtStatus::Error:
      return "error";
    case SmtStatus::TransportFailure:
      return "transport-failure";
    case SmtStatus::ParseError:
      return "parse-error";
    }
  return "invalid";
}
inline constexpr std::string_view
status_name (SynthesisReply status) noexcept
{
  switch (status)
    {
    case SynthesisReply::Solution:
      return "solution";
    case SynthesisReply::ClaimedInfeasible:
      return "claimed-infeasible";
    case SynthesisReply::Fail:
      return "fail";
    case SynthesisReply::Unknown:
      return "unknown";
    case SynthesisReply::Unsupported:
      return "unsupported";
    case SynthesisReply::ParseError:
      return "parse-error";
    case SynthesisReply::TransportFailure:
      return "transport-failure";
    }
  return "invalid";
}
inline constexpr std::string_view
evidence_name (Evidence evidence) noexcept
{
  switch (evidence)
    {
    case Evidence::None:
      return "none";
    case Evidence::Bounded:
      return "bounded";
    case Evidence::SolverClaim:
      return "solver-claim";
    case Evidence::CheckedCertificate:
      return "checked-certificate";
    case Evidence::TrustedAssumption:
      return "trusted-assumption";
    }
  return "invalid";
}

inline constexpr bool
is_success (SearchStatus status) noexcept
{
  return status == SearchStatus::Found;
}
inline constexpr bool
is_inconclusive (SearchStatus status) noexcept
{
  return status == SearchStatus::Unknown || status == SearchStatus::Unsupported
         || status == SearchStatus::Limit || status == SearchStatus::Cancelled;
}
inline constexpr bool
is_inconclusive (Verification status) noexcept
{
  return status == Verification::Undecided
         || status == Verification::Unsupported
         || status == Verification::Limit;
}

// Combining statuses never invents success: Found requires an actual candidate
// produced by the owning algorithm, and inconclusive states are preserved.
inline constexpr SearchStatus
combine_search (SearchStatus a, SearchStatus b) noexcept
{
  if (a == SearchStatus::Error || b == SearchStatus::Error)
    return SearchStatus::Error;
  if (a == SearchStatus::Cancelled || b == SearchStatus::Cancelled)
    return SearchStatus::Cancelled;
  if (a == SearchStatus::Limit || b == SearchStatus::Limit)
    return SearchStatus::Limit;
  if (a == SearchStatus::Unsupported || b == SearchStatus::Unsupported)
    return SearchStatus::Unsupported;
  if (a == SearchStatus::Unknown || b == SearchStatus::Unknown)
    return SearchStatus::Unknown;
  if (a == SearchStatus::Found || b == SearchStatus::Found)
    return SearchStatus::Found;
  return SearchStatus::Exhausted;
}

} // namespace libstone::firestone::synth
#endif // FIRESTONE_LIBSYNTH_COMMON_HPP
