#ifndef FIRESTONE_LIBSYNTH_VERSION_SPACE_ALGEBRA_HPP
#define FIRESTONE_LIBSYNTH_VERSION_SPACE_ALGEBRA_HPP

// Materialized finite candidate spaces. Identity, membership and construction
// are caller-owned; a bounded join may return a partial space under Limit.

#include "common.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <unordered_set>
#include <utility>
#include <vector>

namespace libstone::firestone::synth::vsa
{

template <class Candidate, class Hash, class Equal> class Space
{
  Hash hash_;
  Equal equal_;
  std::vector<Candidate> elements_;
  std::unordered_set<Candidate, Hash, Equal> set_;

public:
  Space (Hash hash, Equal equal)
      : hash_ (std::move (hash)), equal_ (std::move (equal)),
        set_ (0, hash_, equal_)
  {
  }

  bool
  insert (const Candidate &candidate)
  {
    if (!set_.insert (candidate).second)
      return false;
    elements_.push_back (candidate);
    return true;
  }
  bool
  contains (const Candidate &candidate) const
  {
    return set_.find (candidate) != set_.end ();
  }
  std::size_t
  size () const noexcept
  {
    return elements_.size ();
  }
  const std::vector<Candidate> &
  elements () const noexcept
  {
    return elements_;
  }

  Space
  unite (const Space &other) const
  {
    Space result (hash_, equal_);
    for (const auto &element : elements_)
      result.insert (element);
    for (const auto &element : other.elements_)
      result.insert (element);
    return result;
  }
  Space
  intersect (const Space &other) const
  {
    Space result (hash_, equal_);
    for (const auto &element : elements_)
      if (other.contains (element))
        result.insert (element);
    return result;
  }
  Space
  subtract (const Space &other) const
  {
    Space result (hash_, equal_);
    for (const auto &element : elements_)
      if (!other.contains (element))
        result.insert (element);
    return result;
  }
  template <class Predicate>
  Space
  filter (Predicate predicate) const
  {
    Space result (hash_, equal_);
    for (const auto &element : elements_)
      if (predicate (element))
        result.insert (element);
    return result;
  }
};

template <class Candidate, class Hash, class Equal, class Build>
Outcome<Space<Candidate, Hash, Equal>>
join (std::span<const Space<Candidate, Hash, Equal>> operands, Build build,
      Budget budget, Hash hash, Equal equal)
{
  auto meter = make_meter (budget);
  Space<Candidate, Hash, Equal> result (hash, equal);
  std::vector<Candidate> chosen;

  auto product = [&] (auto &&self, std::size_t index) -> bool
    {
      if (!meter.consume (Tick::Step, 1))
        return false;
      if (index == operands.size ())
        {
          if (!meter.consume (Tick::Work, 1))
            return false;
          auto candidate = build (
              std::span<const Candidate> (chosen.data (), chosen.size ()));
          if (candidate)
            {
              if (!meter.consume (Tick::Candidate, 1))
                return false;
              result.insert (*candidate);
            }
          return true;
        }
      if (operands[index].size () == 0)
        return true;
      for (const auto &element : operands[index].elements ())
        {
          chosen.push_back (element);
          const bool ok = self (self, index + 1);
          chosen.pop_back ();
          if (!ok)
            return false;
        }
      return true;
    };

  const bool complete = product (product, 0);
  return Outcome<Space<Candidate, Hash, Equal>>{
    meter.status (),
    std::optional<Space<Candidate, Hash, Equal>>{ std::move (result) },
    meter.trace (), Evidence::Bounded,
    complete ? "finite join completed" : "join stopped at explicit budget"
  };
}

} // namespace libstone::firestone::synth::vsa
#endif // FIRESTONE_LIBSYNTH_VERSION_SPACE_ALGEBRA_HPP
