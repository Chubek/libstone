#ifndef FIRESTONE_LIBSYNTH_HOLE_TYPES_HPP
#define FIRESTONE_LIBSYNTH_HOLE_TYPES_HPP

// A small typed production registry. The object language, node matching,
// child extraction, construction and type relation all belong to the caller.

#include "common.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

namespace libstone::firestone::synth::grammar
{

using HoleId = std::size_t;

template <class Candidate, class Type> struct Production
{
  using Split = std::function<std::optional<std::vector<Candidate>> (
      const Candidate &)>;
  using Build = std::function<Candidate (std::span<const Candidate>)>;

  std::vector<HoleId> operands;
  Split split;
  Build build;
};

template <class Candidate, class Type, class TypeOf, class TypeEqual>
class Grammar
{
  struct Hole
  {
    Type type;
    std::vector<Production<Candidate, Type>> productions;
  };

  std::vector<Hole> holes_;
  TypeOf type_of_;
  TypeEqual type_equal_;
  std::size_t max_holes_;

  void
  check (HoleId id) const
  {
    if (id >= holes_.size ())
      throw std::out_of_range ("invalid grammar hole");
  }

public:
  Grammar (TypeOf type_of, TypeEqual type_equal, std::size_t max_holes)
      : type_of_ (std::move (type_of)), type_equal_ (std::move (type_equal)),
        max_holes_ (max_holes)
  {
    if (max_holes_ == 0)
      throw std::invalid_argument ("grammar needs at least one hole");
  }

  HoleId
  add_hole (Type type)
  {
    if (holes_.size () >= max_holes_)
      throw std::length_error ("too many grammar holes");
    holes_.push_back (Hole{ std::move (type), {} });
    return holes_.size () - 1;
  }

  const Type &
  hole_type (HoleId id) const
  {
    check (id);
    return holes_[id].type;
  }

  template <class Split, class Build>
  void
  add_production (HoleId id, std::vector<HoleId> operands, Split split,
                  Build build)
  {
    check (id);
    for (const auto operand : operands)
      check (operand);
    typename Production<Candidate, Type>::Split stored_split (
        std::move (split));
    typename Production<Candidate, Type>::Build stored_build (
        std::move (build));
    if (!stored_split || !stored_build)
      throw std::invalid_argument (
          "production needs split and build callbacks");
    holes_[id].productions.push_back (Production<Candidate, Type>{
        std::move (operands), std::move (stored_split),
        std::move (stored_build) });
  }

  const std::vector<Production<Candidate, Type>> &
  productions (HoleId id) const
  {
    check (id);
    return holes_[id].productions;
  }

  std::size_t
  hole_count () const noexcept
  {
    return holes_.size ();
  }

  // Structural productivity only. No user callbacks are invoked.
  // Each operand occurrence discharges one pending requirement, even
  // when a production names the same hole more than once.
  std::vector<bool>
  productive_holes () const
  {
    std::vector<bool> productive (holes_.size ());
    std::vector<std::vector<std::size_t>> users (holes_.size ());
    std::vector<std::size_t> pending;
    std::vector<HoleId> owners, ready;
    auto mark = [&] (HoleId id) {
      if (!productive[id])
        {
          productive[id] = true;
          ready.push_back (id);
        }
    };
    for (HoleId id = 0; id < holes_.size (); ++id)
      for (const auto &rule : holes_[id].productions)
        {
          if (rule.operands.empty ())
            {
              mark (id);
              continue;
            }
          for (auto operand : rule.operands)
            users[operand].push_back (pending.size ());
          pending.push_back (rule.operands.size ());
          owners.push_back (id);
        }
    for (std::size_t i = 0; i < ready.size (); ++i)
      for (auto rule : users[ready[i]])
        if (--pending[rule] == 0)
          mark (owners[rule]);
    return productive;
  }

  bool
  matches_type (const Candidate &candidate, HoleId id) const
  {
    check (id);
    return static_cast<bool> (
        type_equal_ (type_of_ (candidate), holes_[id].type));
  }
};

// Build terms in layers. Each tuple belongs to the first operand from
// the newest layer. This partitions repeated operands without duplicates.
template <class Candidate, class Type, class TypeOf, class TypeEqual,
          class Accept, class Cost, class Hash, class Equal>
Outcome<Candidate>
synthesize (const Grammar<Candidate, Type, TypeOf, TypeEqual> &grammar,
            HoleId root, Accept accept, Cost cost, Budget budget,
            Hash hash, Equal equal,
            std::optional<std::size_t> max_depth = std::nullopt)
{
  auto meter = make_meter (budget);
  const auto count = grammar.hole_count ();
  auto fail = [&] (SearchStatus status, const char *why)
    {
      meter.mark (status);
      return make_empty_outcome<Candidate> (meter, Evidence::None, why);
    };
  auto limited = [&] ()
    { return fail (SearchStatus::Limit, "grammar search budget reached"); };
  if (root >= count)
    return fail (SearchStatus::Error, "invalid root hole");

  std::vector<HoleId> reachable{root};
  std::vector<bool> visited (count);
  visited[root] = true;
  for (std::size_t i = 0; i < reachable.size (); ++i)
    for (const auto &rule : grammar.productions (reachable[i]))
      {
        if (!meter.consume (Tick::Work)
            || !meter.consume (Tick::Work, rule.operands.size ()))
          return limited ();
        for (auto child : rule.operands)
          if (!visited[child])
            {
              visited[child] = true;
              reachable.push_back (child);
            }
      }

  std::vector<CandidateSet<Candidate, Hash, Equal>> seen;
  for (HoleId h = 0; h < count; ++h)
    seen.emplace_back (hash, equal);
  std::vector<std::vector<Candidate>> values (count);
  std::vector<std::size_t> old (count), available (count);
  for (std::size_t depth = 0; ; ++depth)
    {
      bool changed = false;
      for (auto h : reachable)
        for (const auto &rule : grammar.productions (h))
          {
            if (!meter.consume (Tick::Work))
              return limited ();
            const auto &ids = rule.operands;
            if (ids.empty () != (depth == 0))
              continue;
            const auto n = ids.size ();
            for (std::size_t pivot = 0; pivot < (n ? n : 1); ++pivot)
              {
                if (!meter.consume (Tick::Work, n))
                  return limited ();
                std::vector<std::size_t> lo (n), hi (n);
                bool empty = false;
                for (std::size_t k = 0; k < n; ++k)
                  {
                    const auto id = ids[k];
                    lo[k] = k == pivot ? old[id] : 0;
                    hi[k] = k < pivot ? old[id] : available[id];
                    empty |= lo[k] == hi[k];
                  }
                if (empty)
                  continue;
                if (max_depth && depth > *max_depth)
                  return fail (SearchStatus::Limit, "grammar depth reached");
                auto index = lo;
                std::vector<Candidate> args;
                args.reserve (n);
                for (;;)
                  {
                    if (meter.trace ().candidates >= budget.max_candidates
                        || !meter.consume (Tick::Step)
                        || !meter.consume (Tick::Work, n))
                      return limited ();
                    args.clear ();
                    for (std::size_t k = 0; k < n; ++k)
                      args.push_back (values[ids[k]][index[k]]);
                    auto term = rule.build (args);
                    if (!meter.consume (Tick::Candidate, cost (term)))
                      return limited ();
                    if (!grammar.matches_type (term, h))
                      return fail (SearchStatus::Error, "wrong production type");
                    if (seen[h].insert (term))
                      {
                        const bool found = h == root && accept (term);
                        if (!meter.consume (Tick::Work, 0))
                          return limited ();
                        if (found)
                          return make_outcome (meter, std::optional<Candidate>{
                              std::move (term) }, Evidence::Bounded,
                              "accepted grammar construction");
                        values[h].push_back (std::move (term));
                        changed = true;
                      }
                    std::size_t k = 0;
                    while (k < n && ++index[k] == hi[k])
                      {
                        index[k] = lo[k];
                        ++k;
                      }
                    if (k == n)
                      break;
                  }
              }
          }
      if (!changed)
        return fail (SearchStatus::Exhausted, "reachable grammar fixed point");
      for (auto h : reachable)
        {
          old[h] = available[h];
          available[h] = values[h].size ();
        }
    }
}

namespace detail
{
template <class Candidate, class Type, class TypeOf, class TypeEqual>
bool
derive_node (const Grammar<Candidate, Type, TypeOf, TypeEqual> &grammar,
             HoleId hole, const Candidate &candidate, std::size_t depth,
             std::size_t max_depth)
{
  if (depth > max_depth || hole >= grammar.hole_count ()
      || !grammar.matches_type (candidate, hole))
    return false;
  for (const auto &rule : grammar.productions (hole))
    {
      const auto children = rule.split (candidate);
      if (!children || children->size () != rule.operands.size ())
        continue;
      if (!children->empty () && depth == max_depth)
        continue;
      bool matched = true;
      for (std::size_t i = 0; i < children->size (); ++i)
        matched = matched
                  && derive_node (grammar, rule.operands[i], (*children)[i],
                                  depth + 1, max_depth);
      if (matched)
        return true;
    }
  return false;
}
} // namespace detail

// Accepted means grammar membership under the caller's splitters and type
// relation. It is neither semantic equivalence nor a claim about all programs.
template <class Candidate, class Type, class TypeOf, class TypeEqual>
Check<std::monostate>
derives (const Grammar<Candidate, Type, TypeOf, TypeEqual> &grammar,
         HoleId root, const Candidate &term, std::size_t max_depth)
{
  if (root >= grammar.hole_count ())
    return make_check<std::monostate> (Verification::Refuted, std::nullopt, {},
                                       Evidence::None, "invalid root hole");
  if (!grammar.matches_type (term, root))
    return make_check<std::monostate> (Verification::Refuted, std::nullopt, {},
                                       Evidence::None, "root type mismatch");
  if (!detail::derive_node (grammar, root, term, 0, max_depth))
    return make_check<std::monostate> (Verification::Refuted, std::nullopt, {},
                                       Evidence::None,
                                       "no derivation within depth");
  return make_check<std::monostate> (
      Verification::Accepted,
      std::optional<std::monostate>{ std::monostate{} }, {}, Evidence::Bounded,
      "bounded grammar membership");
}

} // namespace libstone::firestone::synth::grammar
#endif // FIRESTONE_LIBSYNTH_HOLE_TYPES_HPP
